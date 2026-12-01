"""Owner-loop activation of the shared scene inputs, without UI or GPU readbacks."""
from contextlib import ExitStack
import json

from . import on12_auto_motion, on12_motion_assets, on12_reactive_sources, recover
from .on12_reconstruction import MODES


class Controller:
    def __init__(self, case, assets, reactive_sources, *, mode='auto'):
        if mode not in ('taa', *MODES):
            raise ValueError('Choose TAA or an explicit supported SDK mode.')
        self.case = recover.lab(case)
        self.assets = recover.lab(assets)
        self.reactive_sources = recover.lab(reactive_sources)
        self.mode = mode
        self.pins = self.check_inputs()
        self.leases = ExitStack()
        self.prepared = self.armed = self.failed = False
        self.report = dict(format='s7-on12-game-control-v1', mode=mode,
                           input_sha256=self.pins, armed=False, errors=[])

    def check_inputs(self):
        raw, motion_pin = recover._read(self.assets, on12_motion_assets.MAX_BYTES)
        rows = on12_motion_assets.inspect(raw)
        if not all(row['executable_keys'] for row in rows):
            raise ValueError('Use exact native executable shader keys.')
        raw, reactive_pin = recover._read(self.reactive_sources, 52 + 1024 * 68)
        roles = on12_reactive_sources.inspect(raw)
        if not all(any(row[2] == role for row in roles) for role in (
                on12_reactive_sources.WATER, on12_reactive_sources.ANCHOR)):
            raise ValueError('Water and main-colour anchor shader roles are required.')
        colour={(row['vertex_sha256'],row['pixel_sha256']) for row in rows if row.get('colour_motion')}
        selected={(v.hex(),p.hex()) for v,p,role in roles if role==on12_reactive_sources.COLOUR_MOTION}
        if selected!=colour:raise ValueError('Colour motion shader assets and exact source roles must agree.')
        return dict(motion=motion_pin['sha256'], reactive=reactive_pin['sha256'])

    def prepare(self):
        from .load_hook import file_lease
        if self.prepared:
            raise ValueError('The scene controller is already prepared.')
        try:
            for path in (self.assets, self.reactive_sources):
                self.leases.enter_context(file_lease(path))
            if self.check_inputs() != self.pins:
                raise ValueError('Scene inputs changed before the owned game started.')
            self.prepared = True
            self.publish()
        except BaseException:
            self.leases.close()
            raise

    def publish(self):
        try:
            recover._atomic(self.case / 'on12-game-control.private.json',
                            json.dumps(self.report, indent=2).encode())
        except OSError as error:
            # Optional reporting must not terminate a healthy game.
            self.report['report_io_failed'] = type(error).__name__

    def observe(self):
        if not self.prepared or self.armed or self.failed:
            return
        try:
            try:
                state = json.loads(recover._read(
                    self.case / 'on12-spatial-live.private.json', 131072)[0])
            except FileNotFoundError:
                return
            if not isinstance(state, dict):
                raise ValueError('Invalid scene state report.')
            # The camera monitor depends on automatic rendering already being
            # active. Gate on the native scene compositor instead; its exact
            # shader/target guards decide which frames contain a valid scene.
            # Original AA may also be off and must not gate activation.
            ready = (state.get('format') == 's7-on12-spatial-live-v1'
                     and state.get('initialized') is True
                     and state.get('stopped') is False
                     and state.get('scene_only') is True
                     and state.get('failure') == 0
                     and state.get('scene_extent_ready') is True
                     and type(state.get('composite_draw_calls')) is int
                     and state['composite_draw_calls'] > 0
                     and all(state.get(key) is True for key in (
                         'automatic_supported', 'reactive_supported',
                         'taa_supported', 'continuous_taa_supported'))
                     and state.get('projection_jitter_hr') == 0
                     and state.get('native_jitter_remaining', 0) == 0)
            if not ready or self.mode != 'taa' and state.get('reconstruction_ready') is not True:
                return
            # Do not replace a manual command, including a pending stop. Arm
            # once; later Reset/reconnect and explicit disable stay native-owned.
            sequences = (state.get('automatic_sequence', 0), state.get('motion_pose_sequence', 0))
            if any(type(value) is not int or value < 0 for value in sequences):
                raise ValueError('Invalid scene command sequence.')
            if (max(sequences)
                    or (self.case / 'on12-auto-motion.private.command').exists()):
                raise ValueError('Another scene command already owns this game case.')
            on12_auto_motion.request(self.case, 1, self.assets, 0,
                                     self.reactive_sources, jitter=True,
                                     taa=True, continuous=True)
            self.armed = self.report['armed'] = True
            self.report['armed_present'] = state.get('presents')
            self.publish()
            print(json.dumps(dict(event='on12-scene-inputs-armed', mode=self.mode)), flush=True)
        except (OSError, RuntimeError, ValueError) as error:
            self.failed = True
            self.report['errors'].append(dict(type=type(error).__name__, message=str(error)[:512]))
            self.publish()
            print(json.dumps(dict(event='on12-scene-activation-failed',
                                  type=type(error).__name__, game_terminated=False)), flush=True)

    def close(self):
        self.leases.close()
