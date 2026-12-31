"""Read own admitted game facts and send only their public projection over TLS."""
import http.client
import json
import re
import threading
import time
import unicodedata
import uuid
from urllib.parse import urlsplit

from discord_credentials import DiscordError,load,origin
from lan_control import request
from lobby_directory import MAX_MEMBERS
try:
    # Fully verified HTTPS that lets a fresh Windows fetch a missing root once.
    from windows_system import TrustedHTTPSConnection as HTTPS_CONNECTION
except (ImportError, ValueError):
    HTTPS_CONNECTION = http.client.HTTPSConnection


def check_connection(url,key,connection_factory=HTTPS_CONNECTION):
    connection=connection_factory(urlsplit(origin(url)).hostname,timeout=5)
    try:
        connection.request('GET','/v1/publisher',headers={'Authorization':'Bearer '+key})
        response=connection.getresponse();raw=response.read(4097)
        if response.status!=200 or len(raw)>4096:
            raise DiscordError('discord_connection_failed')
        value = json.loads(raw)
        if not isinstance(value, dict) or set(value) != {'ok'} or value['ok'] is not True:
            raise DiscordError('discord_connection_failed')
    except (OSError, ValueError, http.client.HTTPException):
        raise DiscordError('discord_connection_failed') from None
    finally:connection.close()


def printable_title(title):
    # Control and format characters, halves of a surrogate pair (not encodable), private characters, line separators.
    return not any(unicodedata.category(c) in ('Cc','Cf','Cs','Co','Zl','Zp') for c in title)


def native_games(value,expected):
    if (not isinstance(value,dict) or set(value)!={'format','content_id','games'} or
            value['format']!='s7-lobby-games-v1' or value['content_id']!=expected or
            not isinstance(value['games'],list) or len(value['games'])>8):
        raise DiscordError('discord_status_invalid')
    result=[];seen=set()
    for game in value['games']:
        if (not isinstance(game,dict) or set(game)!={'id','title','state','players','capacity','free_slots'} or
                not isinstance(game['id'],str) or not re.fullmatch('[0-9a-f]{8}',game['id']) or game['id']=='00000000' or
                game['id'] in seen or not isinstance(game['title'],str) or not 1<=len(game['title'])<=48 or
                game['title']!=game['title'].strip() or not printable_title(game['title']) or
                any(x in game['title'].lower() for x in ('@','://','weplay1.','discord.gg')) or
                any(type(game[k]) is not int for k in ('players','capacity','free_slots')) or
                not 1<=game['players']<=game['capacity']<=MAX_MEMBERS or not 0<=game['free_slots']<=game['capacity']-game['players'] or
                game['state'] not in ('open','full','started') or
                (game['free_slots']==0 if game['state']=='open' else game['free_slots']!=0)):
            raise DiscordError('discord_status_invalid')
        seen.add(game['id']);result.append(dict(game))
    return result


class Reporter:
    report_path='/v1/report'
    warning_code='discord_publish_failed'
    # An unchanged report is repeated this often; the directory drops one after 180 s, so one may get lost.
    HEARTBEAT=80

    def credentials(self,state):return load(state)

    def __init__(self,state,interface,coordinator,expected,*,warn=None,transport=request,
                 connection_factory=HTTPS_CONNECTION,clock=time.monotonic,
                 room_invitation=None,version=None,helper_root=None):
        credential=self.credentials(state)
        if credential is None:raise DiscordError('discord_not_connected')
        self.url,self.key=credential;origin(self.url)
        self.interface,self.coordinator,self.expected=interface,coordinator,expected
        self.warn,self.transport,self.connection_factory,self.clock=warn,transport,connection_factory,clock
        self.run_id=uuid.uuid4().hex;self.sequence=0;self.registered=False
        self.stop=threading.Event();self.thread=None;self.active_connection=None
        self.last_payload=None;self.last_send=-1000.;self.last_warning=-1000.
        # outcome(ok, listed games) after every look; nudge() makes the next look happen now.
        self.outcome=None;self.woken=threading.Event()
        self.broker=None
        if room_invitation is not None:
            from game_directory import HostBroker
            self.broker=HostBroker(self.url,self.key,self.run_id,room_invitation,expected,version,root=helper_root)

    def send(self,method,games):
        value={'format':'weplay-game-report-v1','run_id':self.run_id,
               'sequence':0 if method=='POST' else self.sequence,'games':games}
        connection=self.connection_factory(urlsplit(self.url).hostname,timeout=5)
        self.active_connection=connection
        try:
            connection.request(method,self.report_path,body=json.dumps(value,separators=(',',':')).encode('utf-8'),
                               headers={'Content-Type':'application/json','Authorization':'Bearer '+self.key})
            response=connection.getresponse();raw=response.read(4097)
            if response.status==409:self.registered=False
            from game_directory import DirectoryError,directory_full
            if directory_full(response.status,raw):raise DirectoryError('directory_full')
            if response.status!=200 or len(raw)>4096:
                raise DiscordError(self.warning_code)
            acknowledgement=json.loads(raw)
            if not isinstance(acknowledgement,dict) or set(acknowledgement)!={'ok'} or acknowledgement['ok'] is not True:
                raise DiscordError(self.warning_code)
        finally:connection.close();self.active_connection=None

    def games(self):
        value=self.transport(self.coordinator,self.interface.address,'games',expected=self.expected,timeout=2)
        return native_games(value,self.expected)

    def poll(self):
        games=self.games()
        if not self.registered:
            self.send('POST', [])
            self.registered = True
            self.last_payload = None  # The new registration is empty.
        payload=json.dumps(games,sort_keys=True,separators=(',',':'))
        if payload!=self.last_payload or self.clock()-self.last_send>=self.HEARTBEAT:
            self.sequence+=1;self.send('PUT',games)
            self.last_payload,self.last_send=payload,self.clock()
        if self.broker:self.broker.poll(games)

    def nudge(self):self.woken.set()

    def tell(self,ok,games=()):
        if self.outcome is None or self.stop.is_set():return
        try:self.outcome(ok,games)
        except Exception:pass  # what the game shows never ends the reports

    def start(self):
        def loop():
            while not self.stop.is_set():
                self.woken.clear()
                try:
                    self.poll()
                    self.tell(True,json.loads(self.last_payload) if self.last_payload else ())
                except (OSError,ValueError,TimeoutError,http.client.HTTPException) as error:
                    self.tell(False)
                    if self.warn and self.clock()-self.last_warning>=60:
                        full=getattr(error,'code',None)=='directory_full'
                        self.last_warning=self.clock();self.warn('directory_full' if full else self.warning_code)
                # A change of the lobby goes out at once, but never more than one report a second.
                pause=min(4,self.broker.interval()-1) if self.broker else 4
                self.stop.wait(1);self.woken.wait(max(0,pause))
        self.thread=threading.Thread(target=loop,name='WePlay-public-status',daemon=True);self.thread.start()
        return self

    def close(self):
        self.stop.set();self.woken.set()
        if self.broker:self.broker.stopped=True
        connection = self.active_connection
        if connection is not None:
            try:connection.close()
            except OSError:pass
        if self.thread:self.thread.join(timeout=8)
        if self.broker:
            try:self.broker.close()
            except (ValueError,OSError,http.client.HTTPException):pass
        if self.registered and (not self.thread or not self.thread.is_alive()):
            self.sequence+=1
            try:self.send('DELETE',[])
            except (OSError,ValueError,TimeoutError,http.client.HTTPException):pass
        self.key=''
