"""Lab only: run several LAN participants on one PC over loopback addresses, never touching the network configuration.

The product LAN transport wants a private LAN address (10/8, 172.16/12, 192.168/16) and a UDP broadcast. Two participants on one
PC would need a second address on the player's adapter, which switches DHCP off on that adapter (it cut the owner's WLAN once),
so the lab does not do that. Instead each participant uses its own 127.0.0.N address:

* `enable()` lets the two address checks of the LAN transport accept 127.0.0.2..254 (this process only);
* the announcement is sent as unicast to the listen ports of the other participants (loopback has no broadcast);
* the listener of each participant binds its own port.

What this still exercises: the lobby gateway on TCP 9113 per address, the invitation request, the control and seat streams, the
roster, the late bind and the game itself. What it does not: the real adapter, the broadcast, the firewall (the real broadcast
was seen once between two sockets of this PC on its LAN address).
"""
import ipaddress
import socket


def enable():
    import crossplay_lan
    import lobby_directory
    original = lobby_directory.private_address

    def allow(value):
        if isinstance(value, str):
            try:
                address = ipaddress.IPv4Address(value)
            except ValueError:
                return original(value)
            if str(address) == value and address.is_loopback and address.packed[-1] not in (0, 255):
                return value
        return original(value)
    lobby_directory.private_address = allow
    crossplay_lan.private_address = allow


def address(index):
    """127.1.0.2 for the first participant, then .3, .4 ... (not 127.0.0.x: the room's own seat addresses are 127.0.0.2-9)"""
    if not 0 <= index <= 252:
        raise ValueError('index')
    return f'127.1.0.{index + 2}'


def listen_port(index, base=19114):
    return base + index


def unicast_sender(ports):
    """A replacement for Announcer._send: one datagram to each port on 127.0.0.1, sent from the announcing address."""
    def send(announcer, data):
        sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        try:
            sock.bind((announcer.overlay.address, 0))
            for port in ports:
                sock.sendto(data, ('127.0.0.1', port))
        finally:
            sock.close()
    return send
