"""Bounded public-data bridge; room changes happen only after normal game exit."""
import os
from pathlib import Path
import secrets
import threading
import time

import compatibility
import game_directory
from crossplay_late_join import create_index

SNAPSHOT='global-games-v1.txt'
REQUEST='global-join-v1.txt'
LOCK_REQUEST='room-lock-v1.txt'
HEADER='weplay-games-ui-v1|'


KINDS={'public':'p','lan':'l'}


def with_kind(row,kind):
    """A directory row plus the lobby's kind (the shared lobby list shows LAN and public games together)."""
    if kind not in KINDS:raise game_directory.DirectoryError('directory_invalid')
    return dict(row,kind=kind)


def snapshot(nonce,sequence,rows,allowed):
    value=HEADER+nonce+'|'+str(sequence)+'\n'
    for row in rows:
        kind=row.get('kind','public')
        row=game_directory.validate_game({key:item for key,item in row.items() if key!='kind'})
        state='i' if row['content_id'] not in allowed else {'open':'o','full':'f','started':'s'}[row['state']]
        line='|'.join((row['id'],state,str(row['players']),str(row['capacity']),row['title'].encode('utf-8').hex(),KINDS[kind]))+'\n'
        if len(value)+len(line)>32768:break
        value+=line
    return value.encode('ascii')


class Bridge:
    def __init__(self,root,url,allowed,*,transport=game_directory.request,lan_rows=None):
        self.data=compatibility.plain(Path(root)/'LocalData');self.url=url;self.allowed=set(allowed)
        self.transport=transport;self.nonce=secrets.token_hex(16);self.sequence=0;self.join_expiry={}
        self.stop=threading.Event();self.thread=None;self.pending=None
        self.lan_rows=lan_rows;self.kinds={};self.pending_kind=None

    def write(self,rows):
        self.sequence+=1
        raw=snapshot(self.nonce,self.sequence,rows,self.allowed)
        temporary=compatibility.plain(self.data/('directory-'+self.nonce+'.tmp'))
        target=compatibility.plain(self.data/SNAPSHOT)
        try:
            with temporary.open('xb') as stream:stream.write(raw)
            os.replace(temporary,target)
        finally:temporary.unlink(missing_ok=True)
        displayed={line.split('|',1)[0] for line in raw.decode('ascii').splitlines()[1:]}
        self.kinds={row['id']:row.get('kind','public') for row in rows}
        self.join_expiry={row['id']:row['expires_at'] for row in rows
                          if row['id'] in displayed and row['state']=='open'
                          and row['free_slots']>0 and row['content_id'] in self.allowed}

    def start(self):
        self.data.mkdir(exist_ok=True)
        for name in (SNAPSHOT,REQUEST):
            path=compatibility.plain(self.data/name)
            if path.is_file():
                if path.stat().st_size>32768:raise game_directory.DirectoryError('directory_invalid')
                raw=path.read_bytes()
                if name==SNAPSHOT and not raw.startswith(HEADER.encode('ascii')):raise game_directory.DirectoryError('directory_invalid')
                if name==REQUEST and not __import__('re').fullmatch(rb'[0-9a-f]{32}:[0-9a-f]{32}',raw):raise game_directory.DirectoryError('directory_invalid')
                path.unlink()
        self.write([])
        def refresh():
            rows = []
            while not self.stop.is_set():
                if self.url is not None:
                    try:rows=game_directory.listing(self.url,transport=self.transport)
                    except (OSError, ValueError):pass
                now = time.time()
                rows = [row for row in rows if row['expires_at'] > now]
                if self.stop.is_set():break
                try:self.write([with_kind(row,'public') for row in rows]+self.lan())
                except OSError:
                    pass  # A temporary file-sharing failure should not end refresh.
                except ValueError:
                    break
                self.stop.wait(10)
        self.thread=threading.Thread(target=refresh,name='WePlay-global-games',daemon=True);self.thread.start()
        return self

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
            except game_directory.DirectoryError:continue
            if row['expires_at']>now:result.append(with_kind(row,'lan'))
        return result

    def check_request(self):
        """Take the player's chosen lobby from the game's request file (while it runs or after it ended)."""
        request=compatibility.plain(self.data/REQUEST)
        try:
            if request.is_file() and request.stat().st_size==65:
                value=request.read_bytes().decode('ascii')
                nonce,identifier=value.split(':')
                if nonce == self.nonce:
                    request.unlink(missing_ok=True)
                    # An all-zero id asks for a new lobby of the running game (crossplay_late_join.CREATE_ID).
                    if create_index(identifier) is not None or self.join_expiry.get(identifier, 0) > time.time():
                        self.pending = identifier
                        self.pending_kind = self.kinds.get(identifier, 'public')
        except (ValueError,UnicodeError,OSError):pass
        return self.pending

    def take_lock(self):
        """(map path, players) once after the host pressed the room-lock button in the game's lobby, else None.

        The game writes `<nonce>:<players>:<map path as hex>` (native `weplay-room-lock-v1`, checked against this
        bridge's nonce); the path is validated by LobbyHost.lock.
        """
        request=compatibility.plain(self.data/LOCK_REQUEST)
        try:
            if not request.is_file() or request.stat().st_size>1024:return None
            value=request.read_bytes().decode('ascii')
            request.unlink(missing_ok=True)
            nonce,players,encoded=value.split(':')
            if nonce!=self.nonce or len(players)!=1 or not players.isdigit() or len(encoded)%2 or not 2<=len(encoded)//2<=255:return None
            return bytes.fromhex(encoded).decode('ascii'),int(players)
        except (ValueError,UnicodeError,OSError):return None

    def close(self):
        if self.stop.is_set():
            return
        self.stop.set()
        if self.thread:self.thread.join(timeout=7)
        try:
            self.check_request()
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
