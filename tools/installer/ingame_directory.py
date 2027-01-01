"""Bounded public-data bridge; room changes happen only after normal game exit.

The snapshot also carries the one status line of the running game's WePlay Online attempt
(docs/CROSSPLAY-USABILITY-PLAN.md, "Stage 2 design"); the game's request file is always consumed.
"""
import os
from pathlib import Path
import re
import secrets
import threading
import time

import compatibility
import game_directory
from lobby_directory import MAX_MEMBERS
from online_session import CANCEL_ID, CREATE_ID, IN_LOBBY, LEFT_ID, LOOK_ID, RESTART_ID, RESTART_LOCK, create_index

SNAPSHOT='global-games-v1.txt'
REQUEST='global-join-v1.txt'
LOCK_REQUEST='room-lock-v1.txt'
HEADER='weplay-games-ui-v1|'
STATUS='#s|'
REQUEST_TEXT=re.compile(rb'([0-9a-f]{32}):([0-9a-f]{32})')
# RESTART_LOCK: the Gold host of a bound room has no join command (the adapter refuses it); its restart request
# for a new lobby comes through the room-lock file with this pseudo map path.
AUTO_OPEN_SECONDS=90
# A lobby whose host did not answer a join is listed as not joinable for this long.
BLOCK_SECONDS=60
# The public list, and the look at the announced LAN lobbies in between.
REFRESH_SECONDS=10
# While this game sits in a room nobody can pick another lobby: the public list is asked for this rarely.
ROOM_REFRESH_SECONDS=120
# Nobody looks at the list (no word from the panel for LOOK_SECONDS; it repeats itself every 45 s): this rarely.
IDLE_REFRESH_SECONDS=60
LOOK_SECONDS=60
LAN_SECONDS=2
RESERVED=frozenset((CREATE_ID,RESTART_ID,CANCEL_ID,LEFT_ID,LOOK_ID))


KINDS={'public':'p','lan':'l'}


def with_kind(row,kind):
    """A directory row plus the lobby's kind (the shared lobby list shows LAN and public games together)."""
    if kind not in KINDS:raise game_directory.DirectoryError('directory_invalid')
    return dict(row,kind=kind)


def status_line(state,reason='',flags='',count=0):
    """`#s|<state>|<reason or ->|<flags or ->|<count>`: the launcher's session state for the in-game panel.

    count is the number of requests of the game this bridge has taken: the panel sees its click was received
    when the number changes, whatever the state is afterwards.
    """
    for part in (state,reason,flags):
        if not isinstance(part,str) or not re.fullmatch('[a-z0-9_]{0,40}',part):raise game_directory.DirectoryError('directory_invalid')
    if not state or type(count) is not int or not 0<=count<10**9:raise game_directory.DirectoryError('directory_invalid')
    return STATUS+state+'|'+(reason or '-')+'|'+(flags or '-')+'|'+str(count)+'\n'


def members_line(names):
    """`#m|<name hex>,<name hex>...`: the players in the hosted lobby, host first (its game shows who joined)."""
    names=[name for name in names if isinstance(name,str) and 0<len(name)<=32][:MAX_MEMBERS]
    return '#m|'+','.join(name.encode('utf-8').hex() for name in names)+'\n' if names else ''


def rules_line(name):
    """`#v|<name hex>`: the Map Forge variant this guest's game loads with the map of its room."""
    return '#v|'+name.encode('utf-8').hex()+'\n' if name else ''


def snapshot(nonce,sequence,rows,allowed,*,status=None,blocked=(),members=(),versions=(),rules=''):
    """status: (state, reason, flags, count) for a panel of this launcher package, None for an older panel (no `#` line)."""
    value=HEADER+nonce+'|'+str(sequence)+'\n'
    if status is not None:value+=status_line(*status)+members_line(members)+rules_line(rules)
    for row in rows:
        kind=row.get('kind','public')
        try:row=game_directory.validate_game({key:item for key,item in row.items() if key!='kind'})
        except ValueError:continue  # one bad row never empties the list
        state='i' if row['content_id'] not in allowed else {'open':'o','full':'f','started':'s'}[row['state']]
        # Listed, but its host did not answer a join a moment ago: not joinable now (an older panel knows no `n`).
        if state=='o' and row['id'] in versions:state='i'  # refused there: somebody needs a newer WePlay version
        if state=='o' and row['id'] in blocked:state='n' if status is not None else 's'
        line='|'.join((row['id'],state,str(row['players']),str(row['capacity']),row['title'].encode('utf-8').hex(),KINDS[kind]))+'\n'
        if len(value)+len(line)>32768:break
        value+=line
    return value.encode('ascii')


class Bridge:
    def __init__(self,root,url,allowed,*,transport=game_directory.request,lan_rows=None,status=False,language='',auto_open=False,state='idle',reason=''):
        self.data=compatibility.plain(Path(root)/'LocalData');self.url=url;self.allowed=set(allowed)
        self.transport=transport;self.nonce=secrets.token_hex(16);self.sequence=0;self.join_expiry={}
        self.stop=threading.Event();self.thread=None;self.pending=None
        self.lan_rows=lan_rows;self.kinds={};self.pending_kind=None
        # One writer at a time: the refresh thread and the session's status changes share the file.
        self.lock=threading.RLock();self.rows=[]
        # Only a game copy of this launcher package gets the status line (an older panel rejects unknown lines).
        self.status_lines=bool(status);self.state=(state,reason)
        self.language=language if language in ('d','e') else ''
        self.auto_open=time.monotonic()+AUTO_OPEN_SECONDS if auto_open else None
        self.blocked={};self.versions=set();self.malformed_since=None;self.taken=0
        self.members=()
        self.rules=''  # the Map Forge variant of the room this game joins
        self.closed=False
        self.fetched=None
        self.looked=None;self.wake=threading.Event()
        # Flags of the status line: `l` the public list was not read yet, `x` it cannot be reached; for the host's own
        # lobby `p` the list has it, `q` it could not be reported (the reports go on).
        self.listing='l' if url is not None else ''
        self.listed=''

    def set_listed(self,listed):
        """The hosted lobby in the public list: 'p' the directory confirmed it, 'q' reports fail, '' neither."""
        if listed not in ('','p','q'):raise game_directory.DirectoryError('directory_invalid')
        with self.lock:
            if listed==self.listed:return
            self.listed=listed
            self.rewrite()

    def set_closed(self,closed):
        """The host's START closed its room (flag `c`): its game starts the match only after that, so no guest
        joins a room whose start is already held. Cleared when the room ends."""
        closed=bool(closed)
        with self.lock:
            if closed==self.closed:return
            self.closed=closed
            self.rewrite()

    def set_members(self,names):
        """The players in this game's hosted lobby (empty: none); the snapshot is rewritten only when they change."""
        names=tuple(names)
        with self.lock:
            if names==self.members:return
            self.members=names
            self.rewrite()

    def set_rules(self,name):
        """The Map Forge variant of the room this game joins ('' for none): written before the game takes the room."""
        with self.lock:
            if name==self.rules:return
            self.rules=name
            self.rewrite()

    def flags(self):
        if self.auto_open is not None and time.monotonic()>=self.auto_open:self.auto_open=None
        return self.language+('a' if self.auto_open is not None else '')+('c' if self.closed else '')+self.listing+self.listed

    def write(self,rows):
        with self.lock:
            now=time.time()
            self.blocked={key:until for key,until in self.blocked.items() if until>now}
            self.sequence+=1
            raw=snapshot(self.nonce,self.sequence,rows,self.allowed,blocked=self.blocked,members=self.members,rules=self.rules,versions=self.versions&set(self.blocked),
                         status=(*self.state,self.flags(),self.taken) if self.status_lines else None)
            temporary=compatibility.plain(self.data/('directory-'+self.nonce+'.tmp'))
            target=compatibility.plain(self.data/SNAPSHOT)
            try:
                with temporary.open('xb') as stream:stream.write(raw)
                os.replace(temporary,target)
            finally:temporary.unlink(missing_ok=True)
            self.rows=list(rows)
            displayed={line.split('|',1)[0] for line in raw.decode('ascii').splitlines()[1:]}
            self.kinds={row['id']:row.get('kind','public') for row in rows}
            self.join_expiry={row['id']:row['expires_at'] for row in rows
                              if row['id'] in displayed and row['state']=='open' and row['id'] not in self.blocked
                              and row['id'] not in RESERVED
                              and row['free_slots']>0 and row['content_id'] in self.allowed}

    def rewrite(self):
        """Write the current rows again at once (a changed status must not wait for the next refresh)."""
        with self.lock:
            try:self.write(self.rows)
            except (OSError,ValueError):pass  # the regular refresh writes it a moment later

    def set_status(self,state,reason='',detail=''):
        """The session's state for the panel; the snapshot is rewritten at once."""
        status_line(state,reason)
        with self.lock:
            if (state,reason)==self.state:return
            if self.state[0]==IN_LOBBY:self.fetched=None  # out of the room: a fresh list at the next look
            self.state=(state,reason)
            self.rewrite()

    def block(self,identifier,seconds=BLOCK_SECONDS,*,version=False):
        """A listed lobby that cannot be joined now: shown as not joinable for a while. version: not because its host did
        not answer, but because the players there have different WePlay versions; the list says that."""
        with self.lock:
            (self.versions.add if version else self.versions.discard)(identifier)
            self.blocked[identifier]=time.time()+seconds
            self.rewrite()

    def start(self):
        self.data.mkdir(exist_ok=True)
        # Leftovers of an earlier run. The adapter creates its request files with CREATE_NEW: a file that stays
        # makes every later click fail, so each one is removed whatever it holds.
        for name in (SNAPSHOT,REQUEST,LOCK_REQUEST):
            path=compatibility.plain(self.data/name)
            if path.is_file():path.unlink()
        self.write([])
        def refresh():
            rows = []
            while not self.stop.is_set():
                if self.url is not None and self.due():
                    self.fetched=time.monotonic()
                    try:
                        rows=game_directory.listing(self.url,transport=self.transport)
                        self.listing=''
                    except (OSError, ValueError):self.listing='x'
                now = game_directory.server_time()
                rows = [row for row in rows if row['expires_at'] > now]
                if self.stop.is_set():break
                try:self.write([with_kind(row,'public') for row in rows]+self.lan())
                except OSError:
                    pass  # A temporary file-sharing failure should not end refresh.
                except ValueError:
                    # A row or a path this snapshot cannot carry. The refresh goes on (it ended here once, and the
                    # panel then said "no fresh list" until the game was restarted): the launcher is alive, so the
                    # status line is written with an empty list and the next round tries the rows again.
                    rows = []
                    try:self.write([])
                    except (OSError,ValueError):pass
                self.rest()
        self.thread=threading.Thread(target=refresh,name='WePlay-global-games',daemon=True);self.thread.start()
        return self

    def due(self):
        with self.lock:
            now=time.monotonic()
            if self.fetched is None:return True
            seen=self.looked is not None and now-self.looked<LOOK_SECONDS
            pause=ROOM_REFRESH_SECONDS if self.state[0]==IN_LOBBY else 0 if seen else IDLE_REFRESH_SECONDS
            return now-self.fetched>=pause

    def look(self):
        """The panel shows the list now: a list older than one refresh is asked for at once."""
        with self.lock:
            now=time.monotonic()
            self.looked=now
            if self.fetched is not None and now-self.fetched>=REFRESH_SECONDS:self.wake.set()

    def rest(self):
        """Until the next public list. LAN lobbies are announced every few seconds and live for ten: a new, changed
        or closed one shows at the next look."""
        if self.lan_rows is None:
            self.wake.wait(REFRESH_SECONDS);self.wake.clear()
            return
        plain=lambda rows:[{key:item for key,item in row.items() if key!='expires_at'} for row in rows]
        for _ in range(REFRESH_SECONDS//LAN_SECONDS):
            woken=self.wake.wait(LAN_SECONDS)
            if self.stop.is_set():return
            if woken:
                self.wake.clear()
                return
            found=self.lan()
            with self.lock:
                if plain(found)==plain(row for row in self.rows if row.get('kind')=='lan'):continue
                try:self.write([row for row in self.rows if row.get('kind')!='lan']+found)
                except (OSError,ValueError):pass  # the regular refresh writes it a moment later

    def lan(self):
        """Unexpired LAN lobbies announced on this network (empty without a LAN source or on error)."""
        if self.lan_rows is None:return []
        try:found=list(self.lan_rows())
        except (OSError,ValueError):return []
        now=time.time()
        result=[]
        for row in found[:32]:
            try:
                row=game_directory.validate_game({key:item for key,item in row.items() if key!='kind'})
            except ValueError:continue
            if row['expires_at']>now:result.append(with_kind(row,'lan'))
        return result

    def take_request(self,*,owner=True):
        """The id the game asked for with this bridge's nonce, once; else None. The file never stays.

        A running bridge (`owner`) owns the request file: a request with another nonce, a leftover of an earlier
        run or a file of the wrong size is deleted, because the adapter creates the file with CREATE_NEW and a file
        that stays would make every later click fail. A malformed file is given one second (the adapter may still
        be writing it). A bridge that was closed (`owner=False`) only takes requests with its own nonce.
        """
        request=compatibility.plain(self.data/REQUEST)
        try:
            if not request.is_file():
                self.malformed_since=None
                return None
            raw=request.read_bytes() if request.stat().st_size==65 else b''
        except OSError:return None  # still being written, or just removed: the next poll sees it
        match=REQUEST_TEXT.fullmatch(raw)
        mine=match is not None and match.group(1).decode('ascii')==self.nonce
        if not mine:
            if not owner:return None
            if match is None:
                now=time.monotonic()
                if self.malformed_since is None:self.malformed_since=now
                if now-self.malformed_since<1:return None
        self.malformed_since=None
        try:request.unlink(missing_ok=True)
        except OSError:return None
        if not mine:return None
        identifier=match.group(2).decode('ascii')
        if identifier==LOOK_ID:
            self.look()
            return None
        self.received()
        return identifier

    def received(self):
        """A request of the game was taken: the panel sees the new count at once (its click arrived)."""
        with self.lock:
            self.auto_open=None  # the player is using the panel: no more opening by itself
            self.taken+=1
            self.rewrite()

    def joinable(self,identifier):
        """A lobby the current snapshot shows as open (the player can only have picked one of those).

        A LAN row lives ten seconds from its last announcement, about as long as the snapshot: what counts is the
        host's latest announcement, not the one the snapshot was written from (two of three second joins of lab run
        race-r1 failed with "this lobby is gone" while the host kept announcing it)."""
        with self.lock:
            # Public rows expire by the directory's clock, LAN rows by this PC's own.
            now=time.time() if self.kinds.get(identifier)=='lan' else game_directory.server_time()
            if self.join_expiry.get(identifier,0)>now:return True
            if self.kinds.get(identifier)!='lan' or identifier in self.blocked:return False
        return any(row['id']==identifier and row['state']=='open' and row['free_slots']>0
                   and row['content_id'] in self.allowed for row in self.lan())

    def kind_of(self,identifier):
        with self.lock:return self.kinds.get(identifier,'public')

    def check_request(self,*,owner=True):
        """Take the player's chosen lobby from the game's request file (while it runs or after it ended)."""
        identifier=self.take_request(owner=owner)
        # An all-zero id asks for a new lobby of the running game (crossplay_late_join.CREATE_ID).
        if identifier is not None and identifier not in (RESTART_ID,CANCEL_ID,LEFT_ID,LOOK_ID) and (
                create_index(identifier) is not None or self.joinable(identifier)):
            self.pending=identifier
            self.pending_kind=self.kind_of(identifier)
        return self.pending

    def take_lock(self):
        """(map path, players) once after the host pressed the room-lock button in the game's lobby, else None.

        The game writes `<nonce>:<players>:<map path as hex>` (native `weplay-room-lock-v1`, checked against this
        bridge's nonce); the path is validated by LobbyHost.lock. The file never stays, whatever it holds.
        """
        request=compatibility.plain(self.data/LOCK_REQUEST)
        try:
            if not request.is_file():return None
            size=request.stat().st_size
            value=request.read_bytes().decode('ascii') if 0<size<=1024 else ''
            request.unlink(missing_ok=True)
            nonce,players,encoded=value.split(':')
            if nonce==self.nonce and bytes.fromhex(encoded).decode('ascii')==RESTART_LOCK:self.received()
            if nonce!=self.nonce or len(players)!=1 or not players.isdigit() or len(encoded)%2 or not 2<=len(encoded)//2<=255:return None
            return bytes.fromhex(encoded).decode('ascii'),int(players)
        except (ValueError,UnicodeError,OSError):return None

    def close(self):
        if self.stop.is_set():
            return
        self.stop.set();self.wake.set()
        if self.thread:self.thread.join(timeout=7)
        try:
            # After the stop this bridge may have a successor: only a request with its own nonce is taken.
            self.check_request(owner=False)
        finally:
            path = compatibility.plain(self.data / SNAPSHOT)
            prefix = (HEADER + self.nonce + '|').encode('ascii')
            try:
                with path.open('rb') as stream:
                    owned = stream.read(len(prefix)) == prefix
                if owned:
                    path.unlink(missing_ok=True)
            except FileNotFoundError:
                pass
