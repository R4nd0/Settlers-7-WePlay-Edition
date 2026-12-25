# Addresses of the original online protocol

Look-up tables for the code behind [PROTOCOL.md](PROTOCOL.md), [LOCAL-SESSIONS.md](LOCAL-SESSIONS.md) and the network pump in
[LAN-AND-INTERNET.md](LAN-AND-INTERNET.md). Those pages explain the protocol; this one says where each point stands in the
program. Everything was found by reading the program, not by running it, unless a row says otherwise.

**Build.** `Settlers7R.exe` 1.12.1395 (Ubisoft), x86, SHA-256
`4ef51632a8a193050ebe8ef3f3fe38a9b240b4aa57ff62a4f381bc0f539df64f`. Virtual addresses at the preferred base `0x400000`, hex without
`0x`. The addresses do not hold for Steam or Gold. A table has a Steam column only if a Steam
address is known; single ones are in [Steam addresses](#steam-addresses).

**File offset** of code = virtual address minus `400C00` (`E78DDC` is at `A781DC`).

**Signs.** `a`..`b` is a stretch inside one function, `a` > `b` means a calls b, `+14` is an offset in the object of the row.

## UbiServices bootstrap

### Start of the login and the ready check

| Address | What |
| --- | --- |
| `D49B80` | game method that starts the login (in vtable `109CB40`); calls `E43C90` at `D49CFD` with an empty token |
| `E43C90` | wrapper of `E43810` (call `E43CF3`), `ret 14h` |
| `E438DF`..`E43907` | `AAF7B0` > `ABD920` > `AC4B30`: is the SessionInfo valid? |
| `E439B7`, `E43A8B` | text "UbiServices login must finish before RendezVous login"; error 4 through `E58DB0`, `E5FB70` |
| `AD0940` | valid = ticket not empty and deadline +50/+54 not over |
| `AC0800`, `A23BC0` | clock value for it; 64-bit division by 1,000,000 |

### The way of the ticket

| Address | What |
| --- | --- |
| `E43AFD`..`E43B23` | empty token: take the ticket from the SessionInfo (`AAF7B0`, `ABD920`) |
| `AC0790` | returns the ticket string, `[[wrapper+8]+14]` |
| `AC1530`, `E599D0` | read the counted string (inline text below 10h), copy it |
| `E43B34`..`E43B6C` | allocates `JobFacadeLogin`, 140h bytes |
| `E44170` | its constructor; `E44213`..`E44220` ticket to +130. Others: owner +128, address +12C, port +134, facade +138, sandbox +13C |
| `E43B8C`..`E43B92`, `E63740` | sets the facade, queues the job |
| `E65D90` | sets the next step of a job; here `ProcessRVLogin` = `E44B60` |
| `E442B2` | log: UbiServices authenticated, RendezVous login is next |
| `E44BD2` > `E8AAD0` | login with token, address, port, sandbox, facade, configuration URL |
| `E8AB37`..`E8AB54` | refuses an empty token |
| `E8ABA6` > `E8A2A0` | chooses the sandbox mode, see configuration |
| `E8A6CE` > `E8C670` | makes the backend job; `E8C705`..`E8C712` token to +15C |
| `E90420` | sets the facade of the job, +274 |
| `E905B0` | tests the token again (`E90629`..`E90637`, up to `E90706`); empty: Core error 10, text at `E9068A` |

### Session answer

| Address | What |
| --- | --- |
| `AC8B43`..`AC8B89` | builds the URL; text `/profiles/sessions` at `108170C` |
| `A9C34B`, `A9C352` | `JobGetSessionInfo::reportOutcome`: callback `B12E40`, set through `B56700` |
| `B12E5F`..`B12E69` | callback: asynchronous state must be 2 |
| `B12F1E`..`B12F33` | HTTP state must be 2xx |
| `AAFE10`, `A4D6B0` | get and handle the body |
| `B13050` | makes the SessionInfo data, 78h bytes, constructor `A46760`; player credentials come from the job, +FC, at `B13047` |
| `B13082` > `AA71E0` | reads the JSON; `B134CC` is the failure path |
| `B1341A`..`B13450` | stores the result in the job |
| `B13474` > `B208B0` | reports success: result through `B346A0`, then job state 4 through `B33730` (`B2097D`..`B20981`) |

### JSON fields

Descriptor flag 2 = required, 1 = optional.

| Address | What |
| --- | --- |
| `AA75CF`..`AA779A` | fourteen field descriptors; `ticket` at `AA75E1`, `AA7671`, goes to +14 |
| `AA77BF` > `A68BD0` | general JSON reader; `A68F42` collects the required fields, `A69827` tests that none is missing |
| `AA77EE`, `AA79AE` | profileId: test, error text |
| `AA7C30` | error text for a wrong userId |
| `AA7D21`, `AA7E41` | spaceId: test, error text |
| `AD02B0` | ID test. `AD02D1`: 36 characters; `AD05FD`, `AD0603`, `AD0609`, `AD060F`: hyphen at 8, 13, 18, 23; `AD0615`..`AD062B`: not the zero ID (`12FE930`, points to `107330C`). No test for hex digits |

### Expiration

| Address | What |
| --- | --- |
| `AE0A90` | reads an ISO 8601 date; called at `AA7F46` (`expiration`) and `AA7F7E` (`serverTime`); error text `AE0C77` |
| `AE0AD4`..`AE0AE4` | length must be 10, or 19 and more |
| `AE0E05`..`AE0E19` | year (`atoi`, characters 0 to 3) |
| `AE1045`..`AE1060`, `AE1088`..`AE10A3`, `AE10CB`..`AE10E6` | hour, minute, second (11, 14, 17) |
| `AD0280` | ranges: month 1 to 12, day 1 to 31, hour to 23, minute and second to 59. The length of the month is not tested |
| `AA8169`..`AA81DB` | compares both times (`AA8194`), converts them (`AB5090`), difference `AA81BE`..`AA81D0` |
| `AA81DF`, `AA82A2` | bad times: `A4CB80` ms = 3 hours; its text |
| `AA8329`..`AA834D` | writes the local deadline to +50/+54 |

### Parameter flags +71 and +72

| Address | What |
| --- | --- |
| `A46823` | constructor `A46760` clears both |
| `A46830` | constructor with two booleans. An empty SessionInfo gives 0,0 (`A46DF9`..`A46DFF`, `A51180`..`A51186`). It is no offline switch |
| `AF41B0` | `processParametersApplication`, bound at `B2297F`, `B2299F`: state 2 (`AF41D6`), apply `AE2840` (`AF425B`), +71 = 1 (`AF4269`) |
| `AF54A0` | `processParametersSpace`, bound at `B22B28`, `B22B45`: state 2 (`AF54C8`), apply `AE3420` (`AF54EE`), `B31360` (`AF54F6`), +72 = 1 (`AF5501`) |
| `B312D0` | second way for +71 (`B312E9`); called at `AF47B7`, `AF5077` |
| `B31320` | second way for +72 (`B3134B`) |
| `B31360` | copies the parameters into the facade, writes both flags (`B314E6`, `B3150B`), builds the SessionInfo anew |
| `AF49D0`, `AF4A8A` | callback after a new population (bound at `B22A37`, `B22A57`); sets the application parameters |
| `AF47CF`..`AF481C` | next: update the population or `requestParametersSpace` (`B22AD0`) |

### Taking over the session and what follows

| Address | What |
| --- | --- |
| `A84CB0` | `JobLogin::checkUniqueProfileId`, bound at `B23B29`, `B23B46`; state test `A84D59` |
| `A84D82`, `A84D9E`, `A84DAB` | profile of the facade: form, compare with the answer, text "another facade" |
| `A84EB3` > `B33450` | SessionManager takes the session; `B33470`..`B334C6` needs valid player credentials |
| `B33515`..`B33529`, `B33531`..`B3353F`, `B33561`, `B33587` | keeps the old flags +71/+72, changes the data, writes the flags back |
| `A85444`..`A8545E` | next step `applyDynamicUpdates` = `A77B80` |
| `A77C20`, `A77C40` | binds `processPostLogin` = `AF6E50` |
| `B24220`, `B24283` | ends a session but keeps the flags. Flags alone do not mean "logged in" |
| `AF6EF9`, `AF7249` | post login: state 2 of the updates, state of the session |
| `AF6F09`..`AF6F1A`, `AF7035` | feature switch off: session is ended, with a text |
| `AF7329`, `AF740F`..`AF7423` | text about needed work; binds the end of the step |
| `A49630` | `JobPostLogin`; `initiateConnection` = `AC81C0`, bound at `A4963C`, `A4965B` |
| `AC84C9`, `AC84E5`, `AC84F7` | in it: `B24710`, `AD5780`, `AD0CA0` |
| `AC8536`, `AC8558` | next step `startEventsSession` = `B3AC60` |

### End of the login for the game

| Address | What |
| --- | --- |
| `E44C30` | `WaitForLogin`: waits while state +84 is 1; result through `D43DC0`, `E59230` |
| `E44DB0` > `E44460` | `CallOnConnectForClients`: calls +8 of every client's vtable at `E444C3` |
| `E44596` | log: login complete |
| `E44632`..`E4464A` | gives the result to the job (vtable +34) |

## Configuration

| Address | What |
| --- | --- |
| `E8A3DE`..`E8A3F0` | sandbox name against `localhost`, any case |
| `E8A59E`..`E8A5B9` | match: mode 2, `127.0.0.1`, port 2396h = 9110 |
| `E8A831`..`E8A880` | HTTP configuration needs a facade |
| `E8FC20` | sends the request; `E8FC99` tests the facade again, texts `E8FCB8`, `E8FD04` |
| `E8FD69`..`E8FDB4` | application ID: fixed value or facade (`AB0E30` > `4D6740` > `4C4460`) |
| `E8FF5C`..`E8FF7B` | header `Ubi-AppId` |
| `A45200` | GET request, vtable `106F87C`; clone `A8FF30`; method entry `4C59A0` returns 0 |
| `E8FFB9`, `E8FFC0`, `6A61F0` | `AB3850`, then `B295A0` sends; result kept at +290 |
| `E90005`..`E90020` | next step `WaitingForSandboxConfig` = `E90910` |
| `E909DD`..`E909E3` | only HTTP 200 is read |
| `E90DE9`..`E90E0C` | body to JSON. The content type is not tested |
| `A62E80`, `AC1940`, `AC1770` | JSON: find a field, as string (type 4, otherwise empty), as list (type 5, otherwise empty) |
| `E90E99`, `E90EBA`, `E90F04`..`E90F0B` | `public_key`; empty: Core error 4 |
| `E9100D`, `E91025` > `E77190` | turns the AES engine on; stores the key: Base64 (`E6B230`), to Network +2EC |
| `E91044`, `E91065` | `prudp_loadbalancer_url`, to +2A4 |
| `E910AF`, `E910D0`, `E9111C`, `E91143` | `prudp_urls`: list, text, StationURL |
| `E91239`..`E91260` | balancer given: `E90470` (DNS) starts `E8CB80`, which copies address and port and clears the text; then `E908A0` (`ConnectEndPoint`) |
| `E91293` > `E8EB40` | no balancer: choose one of the list, by chance (`E6A6E0`) |
| `E913AE` | empty list: RendezVous error 83h |
| `E912A0`..`E912D6` | copies address and port. No second try with another entry |
| `E8DFC3`..`E8E052` | makes the URL for the login from them, always with `stream=3;sid=1;type=2` |

### StationURL

| Address | What |
| --- | --- |
| `E5D2D0` | makes a StationURL from text (allocation `E5D356`, reading `E5D39E`) |
| `E5E350` | finds `:/`; `E5E720`..`E5E7AB` allows only `prudp` and `udp` |
| `E5E4D0` | reads the rest. `E5E465`..`E5E488` finds `#`, a second one is refused; `E5E48F`..`E5E4AE` reads the part before (flag 0) and after it (flag 1) |
| `E5E500`, `E5E53E`, `E5E572` | splits at `;`, at `=`, chooses the part. Texts: `107182C` "#", `113425C` ";", `105AD74` "=" |
| `E5E583`, `E5E5BF` | `address`, `port` (case matters) |
| `E5E5D5`..`E5E5E0` | port: `atoi`, low 16 bits |
| `E5E665`..`E5E6A9` | values after `#`, own map at +20 |
| `E5DC03`..`E5DC26` | writing: `#` if that map is not empty |
| `E5EAE0`, `E5EB02` | sets `RVCID`; `E5EA00`, `E5EA6E` keep it as a number |
| `E5DB89`..`E5DBAA` | writes numbers with `%s%s%d` (`E5DB9B`): from 80000000h on they are negative |
| `E5DE40`, `E5E030` | read a number, for example `DID`; `type`, 0 if missing |
| `E5EBE0` | StationURL from an RPC string |
| `E5DF50` > `E6D970` | port of the URL (`ntohs`); replaces the 9110 of the job, +16C |
| `E6D990` | resolves an address: `localhost` is `127.0.0.1`; `E6DA33` numeric, no DNS then |
| `E4DD30` | splits a list at `\|` (`E4DD76`, `E4DD8B`; text `10F826C`), makes the entries at `E4DDB8` |
| `E4DE00` | joins a list with `\|` (`E4DE7D`..`E4DE88`) |

## Handshake, SYN and CONNECT

### Reading and writing packets

| Address | What |
| --- | --- |
| `E86CE0` | `PacketIn::Unpack` |
| `E86D27`, `E86DE8`, `E86EA5`, `E86F66` | bytes 0 to 3: source port, target port, type and flags, session |
| `E87027`, `E870EF`, `E871C6` | signature (4), sequence (8), connection signature (10, only SYN and CONNECT) |
| `E8727D`..`E8728E` | key and signature part, only for CONNECT |
| `E8783F`..`E87851` | part number, only for DATA, to +20 |
| `E8793E`..`E87954` | with flag 40h: length field; the end may be **before** the end of the buffer |
| `E87A33`..`E87A43` | without 40h: the end of the buffer |
| `E87A46`..`E87A49` > `E6D080` | cuts the buffer to the packet |
| `E87A54`..`E87A5F` | stream type from the high half of the source port |
| `E87B71`..`E87B96` | checksum test (`E87B83`), through `E6CFB0` |
| `E67600` > `E6C9A0` | copies bytes, no swap |
| `E82380` | writes a packet; head `E823F7`..`E82499` |
| `E823D1`..`E823F0` | adds flag 40h if the stream says so (test at `E823E9`) |
| `E8249E`..`E824FB`, `E82505`..`E8254B` | signature, public key |
| `E82550`..`E82562` | part number |
| `E82584`..`E82717` | payload; an empty one jumps at `E82586` to `E8271E` |
| `E82699`..`E826E7` | length and bytes of the payload |
| `E82740`..`E82769` | checksum |
| `E81AA0` > `E84420` | `PacketOut`; sets ports, type, session, signature, sequence to 0. `E84461`..`E8446B` keeps an empty payload |
| `E846F0` | sequence, +18 |
| `E84A98` | jump table of the types: 0 SYN, 1 CONNECT, 2 DATA, 3 DISCONNECT, 4 PING, 5 USER |

### Checksum and access key

| Address | What |
| --- | --- |
| `E6C8A0` | sum of the 32-bit words, last one filled with 0 |
| `E5C2B0`, `E5C31D` | sets the start value from a text; empty gives 0 |
| `E9B370` > `E9B880` | StreamManager sets it |
| `E9B89B` | tests the number at `1378748` |
| `E9B8A7`..`E9B8C9` | it is 0: text at `13786C8` alone |
| `E9B8ED`..`E9B921` | not 0: text and number, format `113EBF8` `%s%d` |
| `E9B89D`, `E9B8A8`, `E9B8EF`, `E9B8FE` | the only places with these two addresses; nothing writes them |
| `12FD000` | start of `.data`, raw end `1352800`, virtual length `B0E58`. Both values lie behind the raw end, so they start as empty and 0 |

### SYN, addressing, cookie

| Address | What |
| --- | --- |
| `EB9E6F`..`EB9E78` | client makes the SYN: type 0, flags 20h (`EB9E71`) |
| `EB4AD0` | `PRUDPStream::ReceiveIncomingPacket`; SYN goes `EB4C17` > `EB510F` |
| `EB52D8`..`EB5344` | server's SYN ACK: empty packet `EB52F3`..`EB52FD`, ACK flag `EB5306`, sequence `EB531A`, `EB5329`, cookie `EB5330`, address `EB5333`..`EB5336`, target SID `EB533C`, send `EB5B20` |
| `E7A5F0` | `UDPTransport`, vtable `10FE4BC`, +1C = `E7C250` (send) |
| `E7C2B0`..`E7C2C3`, `E7C410`, `E7C413`..`E7C419` | port byte = type << 4 \| SID; source, target |
| `E7FC90` | delivers a packet: target port `E7FCCE` > `E7FF70`, stream `E7FCD8` > `E7FF90`, source port `E7FCF5` > `E7FF80`, its low half as SID `E7FCFD`..`E7FD09` |
| `EB4C20`..`EB4C2C` > `EB4510` | finds the endpoint of a SYN ACK by address and SID |
| `EB4C3E`..`EB4C92` | expected signature (`EB4C72`) against the received one |
| `EB4C98`..`EB4CA5` | no such test for types 0 and 5 (`EB4C9D` for 0) |
| `EBB7AA`..`EBB7DD` | SYN ACK: needs ACK and "connecting" (`EBB7B7`), cookie to +BC (`EBB7DA`) |
| `EB9BC0` | makes a cookie: address and port (`EB9C0C` > `E6D950`, `EB9C22`), time (`EB9C32`), checksum (`EB9C55`), first four bytes (`EB9C64`..`EB9C78`) |
| `EB9A00` | its constructor; key from the clock (`EB9AA7`..`EB9B12`) |
| `EC3360`, `EC34A0`, `EC33F0` | HMAC-MD5 with vtable `110F580`: make, prepare, compute |

### Endpoint and CONNECT

| Address | What |
| --- | --- |
| `EB9CB0`..`EBD690` | code of the endpoint |
| `EB9D57`, `EB9D5D` | CONNECT payload +C8 and answer buffer +C4 start as 0. No direct writer of +C8 was found in `E70000`..`ED0000` |
| `EB9E9F`..`EB9ECC`, `EB9ED7`..`EB9EE4` | own session number +C1, never 0; next one |
| `EB9F5B` | session number of the other side +C0 = 0 |
| `EBAA30` | copies the connection time +A8/+AC |
| `EBB110` | normal send: cookie +BC to the signature (`EBB12C`..`EBB132`), own session (`EBB135`..`EBB13B`) |
| `EBB7B9`..`EBB7CB` | takes C from a CONNECT without ACK |
| `EBB97C`..`EBB97E` | no session test for SYN |
| `EBB984`..`EBB98C`, `EBB992`..`EBB997` | session test; 0 may still be set |
| `EBBB7A`, `EBBBF9`..`EBBBFC` | only CONNECT may set it |
| `EBC680` | jump table for received types; SYN `EBBF6E`, DATA `EBBD94` |
| `EBBF6E`..`EBBF8D` | needs "connecting", ACK, and CONNECT not yet sent (+70) |
| `EBBFAE`..`EBBFBB` | makes the CONNECT, flags 30h (`EBBFB6`) |
| `EBC013`..`EBC046` | makes C from address and time (`EBC028`); written at `EBC20E` |
| `EBC233`..`EBC250` | AES: flag 80h (`EBC24C`) and own public key |
| `EBC256`..`EBC259`, `EBC273` | sends, notes it as sent |
| `EBC2CC` > `EBAD80` | CONNECT ACK: state must be 1 |
| `EBC2D9`, `EBC2FF`, `EBC316` | needs ACK, AES, signature |
| `EBC2E3`..`EBC2F5` > `E6C0B0` | copies the payload into a buffer, if there is one; no test |
| `EBC408`..`EBC41E` > `E79910` | verifies the signature of the server key |
| `EBC4C5`, `EBC4C8` > `EBD030` | shared key |
| `EBC575` > `EBADE0` | ends the repeats of the CONNECT |
| `EBC580` > `EBC8A0` | state 2, "Connected" (texts `EBC8EF`, `EBC92B`) |

### Signature and key exchange

| Address | What |
| --- | --- |
| `EBAA70` | makes the client's key: `ECDH_P256` (`EBAAAC`..`EBAABD`, text `1099D94`), export `ECCPUBLICBLOB` (`EBAB17`, `EBAB69`) |
| `E79910` | verifies: SHA-256 (`E79A55`) over the whole public blob (`E79E17`..`E79E2E`) |
| `E7993A`, `E7994D` | first word of the key must be `31534345` (ECS1); `314B4345` (ECK1) also passes this first test |
| `E79FFB`..`E7A118` | opens `ECDSA_P256` (`E7A00F`, text `1099CDC`), imports the configuration key (`E7A0F1`, text `1099C88`) with `BCryptImportKeyPair` (`E3EDBC`, import `1051D90`) |
| `E7A22E`..`E7A24B` | `BCryptVerifySignature` through `E3EDD4` (import `1051D94`); no DER form |
| `EBD030` | imports the server key (`EBD05E`..`EBD083`), secret (`EBD13A`..`EBD149`), derives 16 bytes (`EBD17B`..`EBD1A3`) |

## DATA, ACK and encryption

### ACK and order

| Address | What |
| --- | --- |
| `EBBC75`..`EBBD1D` | makes the ACK: general `EBBCA1`, `EBBCB5` (type 1, flags 8, returns the payload); for DATA `EBBCD8`..`EBBCEB` (empty) |
| `EBBCF6` | ACK flag, no other flag is taken over |
| `EBBD04`..`EBBD12`, `EBBD16`..`EBBD1A` | sequence (`EBBD07`), part number |
| `EBBD1D` | sends through `EBB110` |
| `EBBD47`..`EBBD65` | only **after** that: decrypts DATA with the key at +850 |
| `EBBD72`..`EBBD7C` | puts it into the receive queue |
| `EBBD94`, `EBBD97` | received DATA; an ACK goes to `EBADE0` |
| `EBADE0` | ends the repeats: finds the packet (`EC0EF0`, compare `EC100C`..`EC1020`), timer (`EBAECA`..`EBAED3`), window (`EBAED8`..`EBAEE5`), next sends (`EBAEEC`). Looks at the sequence only, not at the part |
| `EBE5A0`, `EBE660`..`EBE6DE` | removes the timer of exactly this packet |
| `EBFDA0` | removes it from the window; count `EBFF3E`..`EBFF88`, text "Acknowledged" `EBFF98` |
| `EBB189`..`EBB1C2` | own counter for unreliable DATA (`EBB1AE`) |
| `EBA7B0` | sends reliably; part numbers `EBA8D1`..`EBA8EA` |
| `EBF8E1`..`EBF8E6`, `EC15E1`..`EC15E8` | first reliable sequence is 1 |
| `EC1C80`, `EC1BA0` | receive queue: sort, take the expected one |
| `EBC61A` > `EBA5C0` | joins the parts (`E6C1C0`) |
| `EBC624`..`EBC643` | delivers the message, starts again with part 1 |

### Compression

| Address | What |
| --- | --- |
| `E76462`..`E76468` > `E76B90` | choice from `13177D0` (1 in the file): 1 is Zlib (`E76D6E`), 0 none |
| `E76E6A`..`E76E8D` | for stream types 2 and 3 |
| `E77720` | Zlib engine, vtable `10FDA4C`: +4 = `E779C0` compress, +8 = `E77C90` decompress |
| `EAD2C0`, `EAD2C9` | inflate with 15 window bits: Zlib form |
| `E779D3`..`E77A08` | `UseFlatCompression`: byte 0 and the plain text |
| `E77B63` | deflate, `Z_FINISH` |
| `E77BB2`..`E77C3C` | first byte = size hint, at most 255 |
| `E77C45`..`E77C75` | not smaller: byte 0 and the plain text |
| `E77CAA`, `E77DFF`..`E77E2F` | receive: first byte 0, copy |
| `E77D86`..`E77D8E`, `E77D97` | otherwise inflate, `Z_SYNC_FLUSH`, expects `Z_STREAM_END` |

### AES

| Address | What |
| --- | --- |
| `E76478` > `E770E0` | AES on, from the byte `13177D4` (1 in the file); sets `1378630` at `E77179` |
| `E76EA0` | returns `1378630`: is the sequence copy used? |
| `E78AA0` | AES engine, vtable `10FDF04`: +8 = `E79300` encrypt, +C = `E7F960` decrypt in place, +10 = `E79000` decrypt, +18 = `E79720` set key |
| `E78B4B`..`E78B5C`, `E78C20`..`E78C2A` | opens `AES` (+28) and `RNG` (+2C) |
| `E78D4A`, `E78DCC`..`E78DDC` | block length (+50), CBC |
| `E797D4`..`E797E7` | takes the key bytes as they are |
| `E793D8`..`E793FF`, `E794C3`..`E794DA` | size with padding, plus one block for the IV |
| `E794DF`..`E794EF`, `E794F4`..`E79516` | random IV in front; a copy for BCrypt, which changes it |
| `E7951B`..`E79552`, `E79602`..`E7960B` | encrypts behind the IV; length |
| `E791CA`..`E7921B`, `E79220`..`E79227` | decrypts; length |

### Order of the steps

| Address | What |
| --- | --- |
| `E5CB10` | settings of a stream: +4 compression, +8 cipher |
| `E825A2`..`E825DA` | send: sequence behind the text, little-endian (`E825A6`; `E673B0`..`E673C3` writes raw) |
| `E825EE`..`E82635` > `E7E9C0` | then compress (`E8262B`) |
| `E82638`..`E8266B`, `E8268C`..`E82696` | then set the key and encrypt (`E82693`) |
| `E826EC`..`E82700` | gives the buffer its old length |
| `E87C44`..`E87C7F` | receive: empty is skipped (`E87C66`..`E87C70`); decrypt later, +C8 = 1 (`E87C50`..`E87C61`), or now, +C8 = 0 (`E87C78`) |
| `E86350` | decrypts: key from +C4 (`E863B7`..`E863CD`), `E863D3`..`E863DA` > `E7F960`, copies back (`E7F99D`) |
| `E865C5`..`E865DE` | decompress |
| `E867E5`, `E86810`..`E86836` | takes the sequence copy from the end |
| `E8685B`..`E86868`, `E868C8` | compares (`E8685F`); text about a forged packet |

## RPC

| Address | What |
| --- | --- |
| `E679F0` | new message; four bytes left free (`E680C9`..`E680CD`), reading starts behind (`E67A89`..`E67A8D`) |
| `E67F60` | writes the length without these four (`E67F7B`..`E67F8B`); called at `E92F38`..`E92F49` |
| `E9B290` > `E99C50` | protocol name and request flag |
| `E9A260`, `E99C30` | call ID, method name |
| `E9A110` | reads the request flag |
| `E67470` > `E674E0` | string, at most 254 characters; writes length + 1 and the bytes with the 0 (`E67552`..`E67574`) |
| `EAFCB0`, `EB0630` | string: write, read |
| `EAFC50`, `EB05C0` | StationURL: write, read (then `EB0630`, `E5EBE0`) |
| `EAFBC0`, `EB04F0` | 16-byte ID: write, read (`E5A3C0`) |
| `E673B0`, `E672C0`, `E67230` | raw bytes; boolean: write 0 or 1, read |
| `EB0D00` > `EB0C60` | class versions: count, then name and u16 |
| `EB0230`, `EB0484`, `EB0810` | Variant: write, jump table of the tags, read |
| `E5A960`, `E5A9F0`, `E5AA10`, `E5B330` | Variant from string (tag 4), signed number (1), unsigned number (6); read a string |
| `E97E4B` > `E99C50` | answer: flag 0 |
| `E99BA0` > `E99B00` | answer: result, call ID, body only on success |
| `E92910` > `E99E30` > `E9A2D0` | client reads it and finds the call |
| `E96EFF` > `E59B60`, `E96F0D` > `E59EC0` | adds the `*` to the method name, compares the whole name |

## Login

| Address | What |
| --- | --- |
| `E9663E` | `LoginWithToken_V1`: name `E9664D`..`E96667` (`E97100` gives `LoginProtocol`), call ID `E9667B`..`E96682`, method `E96695`..`E966AE` |
| `E966C5`, `E966CC` | empty class map |
| `E966E3` > `E99720` > `EB0E80` > `E8B320` | adds `ClientVersionInfo` = 1; count at `E8B00D`..`E8B00E` |
| `E966FE` | token |
| `E996C0` | three u16 and one u32 |
| `E96716` | StationURL |
| `E97130` | reads the answer: profile, URL, "redirect" |
| `E88E00` | the profile of the client; to Credentials +0C |
| `E8F591`..`E8F5CA` | assertion: profile is not 0 |
| `E8F15D` > `E5DE40` | `DID` of the URL to Credentials +20 |
| `E8C390`, `E8F0B0` | adds `redirected=true`; follows one redirect, a second one fails |
| `E96310`, `E96322`..`E96351` | `Register_V1`: URL count and URLs |
| `E97240` | reads the answer: connection ID (Credentials +1C), public URL (job +1E0) |
| `E8C420` | local result object, job +E0; not from the wire |
| `E8D990` | `CompleteLogin`: adds the connection ID to the URL, Backend +A8, calls Backend vtable +8 |

### The client's own URLs

| Address | What |
| --- | --- |
| `E782A0`..`E782EC` | makes the PRUDP URL with address |
| `E7CC10`..`E7CC1B`, `E8C367`..`E8C36F` | adds port, SID |
| `E76A50` | copies the list |
| `E767E0` | adds one; double ones are found by the whole text (`E76150` > `E5D700`) |

## Sessions

### Shared readers and writers

| Address | What |
| --- | --- |
| `E4EB60` > `E57D30` | class versions `MatchmakingSession`, `MatchmakingSessionMember`, both 1 |
| `E4EAD0`, `E4EF90` | map string to Variant: write, read (`E4F060`, `E4F06A`) |
| `E4EA40` > `E4E9B0` | map string to map ID to Variant: write |
| `E4EDC0` > `E4EC50` | the same: read (`E4EEA1`, `E4EEAB`) |
| `E51480` | list of 16-byte IDs: write |
| `E558AE` | end of an answer without values |

### Create

| Address | What |
| --- | --- |
| `E51940` | `CreateSession_V1`. Classes `E51A63`..`E51A76`, space `E51A82`, attributes `E51A8E`, routes `E51A9A`, IDs `E51AA6`, number `E51AB8`, member data `E51AC4`, flag `E51AD2` |
| `E54AE9`, `E54B24`..`E54B34` | answer: method, one u32 |
| `D3E9CF` | game, first way: routes from `D433D0`, as text (`D3E9E5`), kept in +1C (`D3E9F4`, `D3E9FB`), number from +7C (`D3EA1C`), flag 1 (`D3EA5E`), call (`D3EA80`, `D3EA83`, `D3EA92` > `E4DD10`) |
| `D3F460` | second way: number 32 (`D3F4C7`), routes (`D3F4EC`, `D3F4EF`) |

### Host route

| Address | What |
| --- | --- |
| `D433D0` | builds it: `prudp:/` (`D43413`, `D4341B`), `RVCID` (`D43437`), `RoutingOption{` (`D4344A`), field `Storm` (`D434E3`, `D43505`) |
| `CEBC60` > `CEBD50` | descriptor: PeerGUID, Version and more; own fields through vtable +18 |
| `CEC1CA`..`CEC242` | `Address`, separated by commas (`CB5840`), then `PeerDescriptorBaseEnd` |
| `C96F64`..`C96F96` | writes `ProfileID{}`, also empty |
| `C8FB60` | reads it (`C8FBB4`..`C8FBE4`); empty is good (`C8FC03`) |
| `B7B017`, `B7B043` | Gw text `v(0)wk(-)` at `10883B0`, through `CED160` |
| `D4D170`, `CDEEE0` | reads `Storm` and `RoutingOption`; loads the descriptor |

### Update and leave

| Address | What |
| --- | --- |
| `E53B25` | `UpdateSession_V1`; answer `E54C50` |
| `E52565` | `LeaveSession_V1`. Classes `E52592`..`E525B6`, space `E525C2`, ID `E525CD`..`E525D4`, flag `E525DF`, string `E525EB` |
| `E54D16`..`E54D2A`, `E54D4A` | answer: method, then to `E558AE` |

### Search and list

| Address | What |
| --- | --- |
| `E53703`..`E53758` | `SearchSessions_V1`; space `E5372E`, selector `E5373A`, filters `E53746` |
| `E55713`..`E55767` > `E56170` | answer: method, reader |
| `E53DB0` | list of sessions: count `E53DEC`, empty `E53DF6` > `E53E5C`, make `E53DFB`, read `E53E0C` > `E4F100` |
| `E54960` | map ID to routes: count `E549FB`, empty `E54A05` > `E54A82`, key `E54A20`, text `E54A2A` |
| `D3C660` | texts `default_session` (`D3C67E`), `default_query` (`D3C68B`) |
| `D4A860` | `default_session_<SpaceId>` (`D4A8C6`, `D4A8CE`) |
| `D400E0`, `D3E6B0` | search with `search_score`; group search with `string4` |
| `D48120`..`D48ABE` | the game reads a result |
| `D48170`, `D4817B`, `D4818D`, `D48792` | routes of this ID, given to `E4DD30` |
| `D48192`, `D48247`, `D4827E` | `echo_session_guid`; missing: skipped |
| `D482D8`, `D483EA` > `BA29B0` | `session_descriptor_type`, given to a factory |
| `D48525`, `D485B9`, `D48627`, `D4867C`, `D486D1` | name, map, most seats, free seats, version |
| `D48729`..`D4872C` | takes the ID |
| `D48763`, `D487F4` | takes the host |
| `D41D23`, `D41DDD`, `D41E7C`, `D41EFC` | the host writes most seats, version, `echo_session_guid`, descriptor type |
| `C9E8E0` | callback of the list (delegate `1093C4C`, `CA8DB0`), seen in the running game; can refuse double or own rows |

### Session record

| Address | What |
| --- | --- |
| `E55D40` | `GetSession_V1`, answer: one session (`E55D6D`, `E55DA8`) |
| `E4F100` | reads a session: +8 `E4F118`, +C `E4F127`, +10 `E4F131`, +18 `E4F143`, +20 `E4F16A`, +24 `E4F179`, +28 `E4F184`, +29 `E4F18F`, members `E4F199` > `E4EB80`, attributes `E4F1A3`, member data `E4F1AD` |
| `E4D5B0` | constructor: all 0 or empty; date at `E4D5F8` > `4C7B10` |
| `E57D50` | member: ID to +4 (`E57D5E`), state to +14 (`E57D71`) |
| `E4E520` | constructor of a member: state 0 |
| `E4E560`, `E4E570` | state is 2, is 3 |
| `E4D800`, `E4D860` | first member with 2; all with 3 |
| `E66CF0`, `E66D70`, `E66D7C` | date: read, make from the local time |
| `E66D20`, `E66D30`, `E66D40`, `E66D50`, `E66D60`, `E66E40` | single parts of the date |

### Join

| Address | Steam | What |
| --- | --- | --- |
| `ED6700` | | job "Join Session" |
| `ED672C` | | login check |
| `ED673B` > `ED7270` | `ED5E2B` | NAT check (`E8 30 0B 00 00`), replaced by the adapter; false: `ED6747` > `ED2090`, end |
| `C8DCA0`, `ED68F0`, `ED6780`, `ED678A` | | good: makes the asynchronous job |
| `ED652C` | | the same check for Quickmatch; not changed |

| Address | What |
| --- | --- |
| `E4DFD7` > `E52010` | `JoinSession_V1`. Classes `E52143`, `E52152`, space `E5215E`, ID `E52170`, member data `E5217C` |
| `D3FC05` | the ID, from request +8 |
| `E54FDE`, `E54FE2` > `E55EF0` | answer: text (`E55F1F`, without target `E55F4F`), session (`E55F80`, without target `E55FBA`) |
| `D3FBFD` | the text goes to session data +1C, prepared at `D48A1C` |
| `D47080` | goes on after the answer: `D4752D`, `D47606`, text `D476F2`, copy `E598E0`, list to `D4D170` (`D47779`), request `D4781C` > `D49B10` > `BABBD0` |
| `BABBD0` | join request to the host. Engine `C0A000`, +8, +4 must be 3 (`BABBF0`..`BABC04`), otherwise `FFF0BDC0` (`BABCB6`); builds it (`B7AED0`), sends it (`BABC73`) |
| `C0BC30` | makes the event `RequestTicketSessionId` of the engine |
| `C0CD90`, `B7D570` | dispatcher of the engine; of its `PlayerManager_Main` |

### Report after the join

| Address | What |
| --- | --- |
| `D3F92D`..`D3F984` | result not positive: failure report; otherwise `E4E2C0` for success |
| `D3F9BE`..`D3F9D6` > `E4E2A0` > `E52F70` | `ReportJoinFailure_V1`: kind from +4 (`E530BA`..`E530C4`), ID from +8 (`E530C9`..`E530D3`) |
| `D48A00` | sets the kind to 0 |
| `D3F98E` > `CC5700` > `CC5640` | makes the text: group (`CC4F20`), description (`CC45F0`), system error |

## Network pump

| Address | Steam | What |
| --- | --- | --- |
| `EC7565`..`EC75AC` | | window messages; each calls `4C8010` > `UPLAY_Update` |
| `EC75CC` | | `WaitMessage`; not reached in the game, because no `Update()` returns 1 |
| `53A790`, `53AA50`, `53C9B0` | | `Update()` of the states GUIOnly, GraphicsAndLogic, TriggerRestart: return 0 |
| `EC7632` | `EC6D22` | asks each frame for "offline" (`8B 50 28 FF D2`), replaced by the adapter |
| `4C7CE0` | `4C7E40` | the question itself, vtable +28, returns +80 |
| `4C7F65` | | constructor of `UPlay::UPlayAdapter`, stores the answer in +80 |
| `112BE3C` | `112A3A4` | its vtable |
| `13789D0` | `1375AC0` | pointer to the object |
| | `4C7B80` | function that returns the object |
| `EC763C` | | offline: skips `52B360`, `ECA140`, `ED7950` |

## Steam addresses

For points of the other tables, from `native/steam_history.h`, which has more of them for the adapter.

| Address | Steam | What |
| --- | --- | --- |
| `E43810` | `E42F80` | login function behind `E43C90` |
| `D49B80`, `D49CFD` | `D49370`, `D494ED` | game method that starts the login, its call |
| `E77190`, `E770E0` | `E764C0`, `E76410` | store the configuration key, turn AES on |
| `D4A860` | `D4A050` | name of the default session |
| `D49B10`, `D4781C` | `D49300`, `D470CC` | join request to the host, its call |
| `ED672C` | `ED5E1C` | login check of the join |
