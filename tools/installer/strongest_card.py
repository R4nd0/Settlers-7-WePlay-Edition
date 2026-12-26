"""Automatic graphics card: the strongest one, for every DXVK variant.

DXVK 3.1.1 gives display number i its card number i (d3d9_interface.cpp) and
never asks which card drives the display. With two cards the second display
therefore got the weaker one, whatever cable it hangs on. A name filter leaves
one card, and DXVK then uses that card for every display.

The cards are read through Vulkan because DXVK compares its filter with the
Vulkan name. A child process does it: a broken driver or overlay must never
take the launcher down. No answer means no filter, that is a start as before.
"""
import ctypes as c
import json
from pathlib import Path
import subprocess
import sys
import unicodedata

FORMAT = 's7-vulkan-cards-v1'
KINDS = {2: 'discrete', 1: 'integrated', 3: 'virtual'}  # VkPhysicalDeviceType; the software renderer is left out
RANK = ('discrete', 'integrated', 'virtual')            # DXVK's own order
MAX_CARDS = 16
# Oldest Vulkan version a card needs: DXVK 2 and later 1.3, DXVK-Async 1.10.3 1.1.
MINIMUM = {'async': (1, 1)}
FILTERS = ('DXVK_FILTER_DEVICE_NAME', 'DXVK_FILTER_DEVICE_UUID')


def read_cards():
    """The cards Vulkan reports to this process."""
    vulkan = c.WinDLL('vulkan-1.dll', winmode=0x800)  # System32 only

    class Application(c.Structure):
        _fields_ = [('type', c.c_int), ('next', c.c_void_p), ('name', c.c_char_p), ('version', c.c_uint32),
                    ('engine', c.c_char_p), ('engine_version', c.c_uint32), ('api', c.c_uint32)]

    class Create(c.Structure):
        _fields_ = [('type', c.c_int), ('next', c.c_void_p), ('flags', c.c_uint32), ('application', c.POINTER(Application)),
                    ('layers', c.c_uint32), ('layer_names', c.c_void_p), ('extensions', c.c_uint32), ('extension_names', c.c_void_p)]

    class Identity(c.Structure):  # VkPhysicalDeviceIDProperties
        _fields_ = [('type', c.c_int), ('next', c.c_void_p), ('device', c.c_uint8 * 16), ('driver', c.c_uint8 * 16),
                    ('luid', c.c_uint8 * 8), ('node_mask', c.c_uint32), ('luid_valid', c.c_uint32)]

    class Properties(c.Structure):  # VkPhysicalDeviceProperties2; the limits behind the name are not read
        _fields_ = [('type', c.c_int), ('next', c.c_void_p), ('api', c.c_uint32), ('driver', c.c_uint32),
                    ('vendor', c.c_uint32), ('device', c.c_uint32), ('kind', c.c_int), ('name', c.c_char * 256),
                    ('rest', c.c_uint8 * 4096)]

    class Heap(c.Structure):
        _fields_ = [('size', c.c_uint64), ('flags', c.c_uint32)]

    class Memory(c.Structure):
        _fields_ = [('types', c.c_uint32), ('type', c.c_uint32 * 2 * 32), ('heaps', c.c_uint32), ('heap', Heap * 16)]

    handle = c.c_void_p
    vulkan.vkCreateInstance.argtypes = [c.POINTER(Create), c.c_void_p, c.POINTER(handle)]
    vulkan.vkDestroyInstance.argtypes = [handle, c.c_void_p]
    vulkan.vkEnumeratePhysicalDevices.argtypes = [handle, c.POINTER(c.c_uint32), c.c_void_p]
    vulkan.vkGetPhysicalDeviceProperties2.argtypes = [handle, c.POINTER(Properties)]
    vulkan.vkGetPhysicalDeviceMemoryProperties.argtypes = [handle, c.POINTER(Memory)]
    vulkan.vkDestroyInstance.restype = vulkan.vkGetPhysicalDeviceProperties2.restype = None
    vulkan.vkGetPhysicalDeviceMemoryProperties.restype = None
    application = Application(type=0, name=b'S7 card list', api=1 << 22 | 1 << 12)
    instance = handle()
    if vulkan.vkCreateInstance(c.byref(Create(type=1, application=c.pointer(application))), None, c.byref(instance)):
        raise RuntimeError('No Vulkan instance.')
    try:
        count = c.c_uint32(MAX_CARDS)
        found = (handle * MAX_CARDS)()
        if vulkan.vkEnumeratePhysicalDevices(instance, c.byref(count), found):  # also when more cards exist
            raise RuntimeError('The cards could not be listed.')
        cards = []
        for device in found[:count.value]:
            identity = Identity(type=1000071004)
            value = Properties(type=1000059001, next=c.addressof(identity))
            memory = Memory()
            vulkan.vkGetPhysicalDeviceProperties2(device, c.byref(value))
            vulkan.vkGetPhysicalDeviceMemoryProperties(device, c.byref(memory))
            if value.kind in KINDS:
                cards.append(dict(name=value.name.decode('utf-8'), kind=KINDS[value.kind], uuid=bytes(identity.device).hex(),
                                  memory=max((h.size for h in memory.heap[:memory.heaps] if h.flags & 1), default=0),
                                  api=[value.api >> 22 & 0x7f, value.api >> 12 & 0x3ff]))
        return cards
    finally:
        vulkan.vkDestroyInstance(instance, None)


def _checked(cards):
    if not isinstance(cards, list) or len(cards) > MAX_CARDS:
        raise ValueError('Unexpected card list.')
    for card in cards:
        name = card['name']
        if (set(card) != {'name', 'kind', 'uuid', 'memory', 'api'} or card['kind'] not in RANK
                or type(card['memory']) is not int or not isinstance(name, str) or not name.strip()
                or len(name.encode('utf-8')) > 256 or any(unicodedata.category(x).startswith('C') for x in name)
                or not isinstance(card['uuid'], str) or len(bytes.fromhex(card['uuid'])) != 16
                or [type(x) for x in card['api']] != [int, int]):
            raise ValueError('Unexpected card.')
    return cards


def cards():
    """The PC's cards, [] when they cannot be determined. Never raises."""
    try:
        result = subprocess.run([sys.executable, '-I', '-B', str(Path(__file__).resolve())], capture_output=True,
                                stdin=subprocess.DEVNULL, timeout=15, creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
        value = json.loads(result.stdout.decode('utf-8'))
        if result.returncode or value['format'] != FORMAT:
            return []
        return _checked(value['cards'])
    except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError):
        return []


def pick(found, renderer='dxvk'):
    """The strongest card, or None when there is no choice to make."""
    usable = [card for card in found if tuple(card['api']) >= MINIMUM.get(renderer, (1, 3))]
    if len(found) < 2 or not usable:
        return None
    return min(usable, key=lambda card: (RANK.index(card['kind']), -card['memory']))  # equal cards: Vulkan's order


def filters(found, renderer='dxvk'):
    """DXVK's filter variables for the strongest card, {} to leave DXVK alone.

    DXVK looks for the text anywhere in the name, with exact case. When it also
    occurs in another card's name ("RX 9070" in "RX 9070 XT", or two equal
    cards), only the card's identity tells them apart; DXVK then needs both.
    """
    card = pick(found, renderer)
    if card is None:
        return {}
    result = {FILTERS[0]: card['name']}
    if sum(card['name'] in other['name'] for other in found) > 1 and any(bytes.fromhex(card['uuid'])):
        result[FILTERS[1]] = card['uuid']
    return result


def automatic(environment, renderer='dxvk'):
    """Add the strongest card to a DXVK environment that names no card yet."""
    if any(name.upper() in FILTERS for name in environment):
        return environment
    return {**environment, **filters(cards(), renderer)}


if __name__ == '__main__':
    print(json.dumps(dict(format=FORMAT, cards=read_cards())))
