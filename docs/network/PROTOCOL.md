# The original online protocol of the History Edition

What the Ubisoft History Edition speaks to its online service, read from the program, and which part the local
service in `Source/` answers. The local service is in use: it carries login, session list, create and join of every
LAN game. Sessions on top of this protocol: [LOCAL-SESSIONS.md](LOCAL-SESSIONS.md).

**Build.** All addresses are virtual addresses at the preferred base `0x400000` of `Settlers7R.exe` 1.12.1395, x86,
SHA-256 `4ef51632a8a193050ebe8ef3f3fe38a9b240b4aa57ff62a4f381bc0f539df64f`. They are no file offsets and do not hold for
Steam or Gold; the Steam addresses that the adapter needs are in `native/steam_history.h`. All integers on the wire are
little-endian.

**Kind of evidence.** The layouts come from static reading. The path HTTP configuration, SYN, CONNECT, DATA, Login,
Register, session calls was then seen with the real game. Points that were only read are marked "read only".

Look-up table of all functions, fields and constants: [PROTOCOL-ADDRESSES.md](PROTOCOL-ADDRESSES.md).

## Overview

| Step | Carrier | Client sends | Service answers |
| --- | --- | --- | --- |
| 1 Configuration | HTTP GET, TCP 9110 | `/public/rendezvous/v1/configuration` | JSON with signing key and PRUDP address |
| 2 SYN | PRUDP, UDP 9111 | 18-byte SYN | 18-byte SYN ACK with the server cookie |
| 3 CONNECT | PRUDP | 92 bytes, its ECDH key | 158 bytes, signed ECDH key |
| 4 DATA | PRUDP, AES-128-CBC | encrypted RPC parts | 15-byte ACK, then encrypted RPC answer |
| 5 Login, Register | RPC | `LoginWithToken_V1`, `Register_V1` | profile ID, URLs, connection ID |
| 6 Keep alive | PRUDP PING | 14 bytes | 14-byte PING ACK |

The game's own match traffic does not use this path. It is a separate UDP protocol ("Storm", ports 3074, 6200, 9103).

Files: `LocalConfigServerCommand.cs` (listeners), `Prudp*.cs` (packets, crypto, session), `Reliable*.cs` (order,
fragments, retries), `LoginRpc*.cs` and `LocalLoginRpcEngine.cs` (login).

## UbiServices bootstrap

The game does not go to step 1 by itself. Before it, the SDK needs a session. A local configuration service alone
therefore does not make the game offline; the adapter replaces whole operations at known callers instead of forcing a
flag ([NATIVE-LOCAL-START.md](../NATIVE-LOCAL-START.md)).

- The login method `D49B80` calls `E43C90` at `D49CFD`, which wraps `E43810`. Owner fields: +0C UbiServices facade, +10 login
  job (state other than 5 is refused as "already in progress"), +20 RendezVous engine.
- `AC4B30` checks the session: payload +71 and +72 must both be non-zero, then `AD0940` wants a non-empty ticket (+14) and
  a deadline (+50/+54) that has not passed.
- **+71 and +72 do not mean "logged in".** +71 is set when the application parameters were applied (`AF4269`, `B312E9`), +72
  when the space parameters were applied (`AF5501`, `B3134B`, `B31360`). The session JSON never sets them; installing a new
  session copies the old flags (`B33515`..`B33587`).
- The ticket goes unchanged from the session to the RendezVous token (`E43AFD`..`E43B23`, job +130, then +15C). An empty
  token is refused at `E8AB37` and `E90629`, also in localhost mode.
- The HTTP client comes from the facade (`E8FC99`, `AB3850`, `A37A10` wants +60 = 1). A made-up facade pointer cannot work.
- Session installation wants valid player credentials (`B33470`) and the same profile as the facade (`A84D9E`).
- After login `E44460` calls vtable +8 of every registered game client. Setting owner +24 to 1 is not the same.

Session JSON (`/profiles/sessions`, parser `AA71E0`, field table `AA75CF`..`AA779A`). Required: `ticket`, `profileId`,
`environment`, `expiration`, `spaceId`, `clientIpCountry`. Optional: `platformType`, `userId`, `nameOnPlatform`, `clientIp`,
`serverTime`, `sessionId`, `rememberMeTicket`, `sessionKey`.

- Dates (`AE0A90`): 10 characters or at least 19, fixed positions, `YYYY-MM-DDTHH:mm:ssZ` fits. The number of days in a
  month is not checked. The lifetime is expiration minus server time; without usable times it is three hours.
- IDs (`AD02B0`): 36 characters, hyphens at 8, 13, 18, 23, not all zero. Hex digits are not checked.

## Step 1: configuration

**Where it goes.** The sandbox name `localhost` (compared without case, `E8A3DE`) selects `127.0.0.1` port 9110
(`E8A59E`). The URL is built at `E8FE09`. It is no command line option: the adapter or the research probe
([tools/research](../../tools/research/README.md)) sets the name.

**Request.** GET with the header `Ubi-AppId` (`E8FF5C`). Only status 200 is parsed (`E909DD`). The content type is not
checked.

**Answer.** One JSON object, not the old Quazal list of Name/Values:

| Field | Type | Meaning |
| --- | --- | --- |
| `public_key` | string | Base64 of the ECDSA P-256 key. Empty fails with Core error 4 (`E90F04`) |
| `prudp_loadbalancer_url` | string | wins over the list when not empty; it is a PRUDP URL that gets a DNS lookup, no HTTP URL |
| `prudp_urls` | list of strings | one entry is taken; several are chosen at random (`E8EB40`), without a second try. Empty: RendezVous error 0x83 |

A missing or wrong type counts as empty.

**PRUDP address.** `prudp:/address=127.0.0.1;port=<UDP port>`. Type `prudp` or `udp`; parameters split at `;` and `=`; names
are case sensitive. The port goes through `atoi` and loses its high bits, so the service checks 1 to 65535 itself. A
numeric address is never looked up. The client always connects with `stream=3;sid=1;type=2` (`E8DFC3`) and ignores
those values in the URL. The HTTP port and the PRUDP port are independent.

**Signing key.** 72 bytes: `45 43 53 31 20 00 00 00` (ECS1, 32), X and Y big-endian, imported as `ECCPUBLICBLOB`
(`E7A0F1`). Not PEM and not DER. The first check also lets ECK1 through (`E7994D`), but that does not make it valid here.

## PRUDP packet

Reader `E86CE0`, writer `E82380`. There is no magic number and no version field, so do not take the packet layout of
another game over by name.

| Offset | Size | Field |
| ---: | ---: | --- |
| 0 | 1 | source virtual port: stream type in the high 4 bits, SID in the low 4 |
| 1 | 1 | destination virtual port, `0x31` for the service (stream 3, SID 1) |
| 2 | 1 | low 3 bits type, high 5 bits flags |
| 3 | 1 | session ID of the sender |
| 4 | 4 | packet signature (a cookie, not the ECDSA signature) |
| 8 | 2 | sequence |
| 10 | 4 | connection signature, only SYN and CONNECT |
| 10 | 1 | part number, only DATA |
| then | | key fields (CONNECT with 0x80), payload length u16 (flag 0x40), payload |
| last 4 | 4 | checksum |

Types (`E848A1`, table `E84A98`): 0 SYN, 1 CONNECT, 2 DATA, 3 DISCONNECT, 4 PING, 5 USER, 6 ROUTE, 7 RAW.

| Flag | Meaning |
| --- | --- |
| 0x08 | is an ACK |
| 0x10 | reliable |
| 0x20 | wants an ACK |
| 0x40 | has a payload length |
| 0x80 | CONNECT only: key fields follow. It does **not** mark encrypted DATA |

**Length.** With 0x40 the packet ends after the declared payload plus 4 bytes and may be shorter than the datagram
(`E8793E`). Without 0x40 it fills the datagram. The service accepts one packet per datagram, by its own choice.

**Checksum** (`E6C8A0`): sum of the little-endian 32-bit words, last word filled with zeros, plus a seed, modulo 2^32. No
CRC and no protection against a forger. The seed is the same sum over an access key (`E5C2B0`). In this build the key is
empty (`13786C8`, `1378748`, read at `E9B880`), so the **seed is 0**; the real game confirmed it.

Synthetic test vector for a DATA ACK (client port `3A`, session `56`, cookie `12345678`, sequence `9ABC`, part `7F`):
`31 3A 0A 56 78 56 34 12 BC 9A 7F 65 2B BE 68`.

## Step 2: SYN and SYN ACK

The SYN has flags 0x20 (0x60 with length) and 18 bytes (20). Answer (native path `EB4AD0`, `EB52F3`..`EB5344`):

| Offset | Value |
| ---: | --- |
| 0, 1 | the two port bytes swapped |
| 2 | `0x08` |
| 3 | 0 |
| 4 | 0 |
| 8 | sequence of the request |
| 10 | server cookie **S** |
| 14 | checksum |

The client takes S without checking it (`EBB7DA`), so any value works. The original makes it with HMAC-MD5 over address
and time (`EB9BC0`); that does not have to be copied. The service uses a random non-zero number and gives the same one
again when the SYN is repeated. The answer must leave from the same UDP socket.

## Step 3: CONNECT and CONNECT ACK

**Two cookies that must not be mixed up.** S comes from the service. The client makes its own cookie **C** and sends it in
the connection signature of CONNECT (`EBC20E`).

| Direction | Packet signature | Session ID |
| --- | --- | --- |
| client to service | S | client's session |
| service to client | C | service's session |

Repeating S in the CONNECT ACK fails at `EB4C8C`. The connection signature of the ACK is 0. The session ID of the service
is its own non-zero byte and stays the same for the whole connection; the client adopts it here (`EBBBF9`).

The request has type and flags `0xB1` (or `0xF1`), no payload and a 72-byte ECDH key: ECK1, `45 43 4B 31 20 00 00 00`, X, Y.
Answer, 158 bytes:

| Offset | Size | Value |
| ---: | ---: | --- |
| 0 | 2 | ports swapped |
| 2 | 1 | `0x89` |
| 3 | 1 | service session |
| 4 | 4 | C |
| 8 | 2 | sequence of the request |
| 10 | 4 | 0 |
| 14 | 2 | 64 |
| 16 | 64 | signature |
| 80 | 2 | 72 |
| 82 | 72 | ECDH key of the service, ECK1 |
| 154 | 4 | checksum |

**Signature.** ECDSA P-256 over SHA-256 of the whole 72-byte ECDH key and nothing else, made with the key from the
configuration (`E79910`, `E79E17`, `E7A22E`). Format r and s with 32 bytes each (IEEE P1363), not DER. The signing key
and the agreement key are two different keys.

**Shared key.** `BCryptDeriveKey(secret, "HASH", NULL, 16 bytes)` (`EBD17B`): SHA-1 of the ECDH secret, first 16 bytes. .NET:
`DeriveKeyFromHash(SHA1)`. A repeated CONNECT must get exactly the same bytes. A CONNECT with payload is refused: the
original echoes the payload (`EBBCA1`), but nobody has seen one.

## Step 4: DATA

### ACK

A DATA packet with 0x20 wants an ACK; 0x10 alone does not (`EBBC78`). The ACK is 15 bytes: ports swapped, `0x0A`, service
session, C, the **same sequence and part**, checksum. No payload. Each packet is confirmed on its own; there is no
"everything up to". The client finds the packet by the sequence only (`EBADE0`, `EC0EF0`). A repeated packet gets the same
ACK again, otherwise a lost ACK never heals.

The original sends the ACK before it decrypts (`EBBD47`), so an ACK proves only the transport. The local service in login
mode is stricter: it confirms after decryption and only when the message was taken in, so that a refused part is sent again.

### Encryption

```
plaintext part + sequence (u16)
  -> envelope: 1 byte, then flat or zlib data
  -> AES-128-CBC, block padding, new random IV
  -> IV (16) + ciphertext (n * 16)
```

| Part | Detail |
| --- | --- |
| Cipher | `E78AA0`; encrypt `E79300`, decrypt `E79000`, key `E797D4`. Padding as PKCS#7. No MAC |
| Envelope byte 0 | the rest is not compressed |
| Envelope byte not 0 | the rest is zlib (15-bit window, not raw deflate). The byte is a size hint (ratio + 1, at most 255), no type and no length |
| Sequence copy | checked **after** unpacking (`E86810`..`E86868`); a mismatch means a forged packet |
| Empty payload | no encryption at all (`E87C66`) |

Zlib and AES are the defaults of this file (`13177D0`, `13177D4`). The body is at least 32 bytes and a multiple of 16.

**Trap:** .NET reads a cut-off zlib stream without an error when the last block is missing, even with a correct Adler
checksum. `78 01 00 02 00 FD FF 01 00 00 04 00 02` shows it. The decoder reads from an input that throws at its end and
also caps the unpacked size at 64 KiB.

### Parts and order

- A long message is cut **before** encryption. Parts are 1, 2, ... 255, 1, ... and the last one is 0. A short message has
  part 0 (`EBA7B0`, `EBA8D1`). A part number is no count.
- Each part is encrypted on its own. Decrypt each one, order by sequence, then join.
- The reliable sequence starts at 1 and also counts the reliable CONNECT (`EC1C80`, `EBF8E1`). A gap stops delivery.
  Unreliable DATA has its own counter (`EBB1AE`).
- A wrong part number drops the message being joined (`EBA5C0`).

### Fragmented answers of the local service

`ReliableResponseQueue`: at most 64 KiB per answer (at most 70 parts) and 947 bytes plaintext per part, two answers waiting, two packets
in flight, repeat after 1 s, four sends, then the connection is closed. A repeat sends the same ciphertext. An ACK must also
match the part, which is stricter than the original. A second packet that is confirmed first does not move the window
past the open one. Receiving: window 32 packets, 256 parts, 64 KiB. Too long answers are refused, never cut.

These numbers are our limits, not those of the original.

## RPC framing

| Order | Field |
| --- | --- |
| 1 | u32 length of the rest |
| 2 | protocol name |
| 3 | u8: 1 request, 0 answer |
| 4 | request: u32 call ID, method name, arguments |
| 4 | answer: u8 result |
| | result 1: call ID, method name **with a real `*` at the end**, return values |
| | result 0: error domain (string), u16 code, call ID; no method |

- **String (qString):** u16 length including the zero byte, then the bytes. Length 0 is a null string, length 1 an empty one.
  Names of protocol and method have at most 254 characters (`E67470`).
- **Class version map:** u32 count, then name and u16 version each.
- **Variant:** 1 tag byte; 0 nothing; 1, 2, 5, 6 eight bytes; 3 one byte; 4 a string; 7 sixteen bytes (`EB0484`). Tag 6 is
  unsigned, tag 1 signed.
- An error with domain Core and code 0 breaks a check in the game.

Functions: message `E679F0`, `E67F60`; request header `E99C50`, `E9A260`, `E99C30`; answer `E99B00`, `E92910`.

## Step 5: login

**LoginWithToken_V1.** Arguments: class map with `ClientVersionInfo` = 1, token, three u16 and one u32, a Variant, a URL.
Return values:

1. profile ID, 16 bytes (u32, u16, u16, 8 bytes)
2. URL (string); its parameter `DID` goes to Credentials +20
3. one byte: **redirect**, not success. 1 sends the client to that URL once; a second redirect fails. A parameter
   `redirected` in the URL has the same effect (`E8F0B0`)

**Register_V1.** Arguments: an **empty** class map, u32 count, URLs. Return values: u32 connection ID (RVCID) and the public
URL. Only after it is the login complete (`E8D990`).

The profile `00000000-0000-0000-0000-000000000002` skips Register. Its purpose is unknown; do not use it.

### Local login

`LocalLoginRpcEngine` makes a new profile ID, DID and connection ID per run. The token is skipped and never read as an
account. For Register it takes the URL with the client's SID (stream 3 or none) and puts in the address and port the
packet really came from. It keeps the other fields and adds **no** `type=2`: that would change the way CompleteLogin goes.
Names, tokens, IDs and content are never logged.

After login a PING (type 4, flags 0x20 or 0x60, empty) gets a 14-byte answer with `0x0C`, same sequence, at most ten per
second. DISCONNECT is not answered.

### Lifetime

| Kind | Idle | At most | Answers after login |
| --- | --- | --- | --- |
| loopback | 2 min | 20 min | 32 |
| lab build (`S7_LOCAL_PAIR_LAB`) | 15 min | 1 h | 512 |
| LAN | 15 min | 24 h | 512 per minute |

A valid request that gets an answer counts as activity, not only a PING. Before that, a player who only used the session
list was thrown out.

## Two faults that must not come back

**A request that came too early was lost.** The client sends the next request before its ACK for Register has arrived. The
service confirmed the DATA, then refused the request; the sequence was used up and no repeat could help. Now a blocked
message stays in the receive queue and is worked on after the ACK. The same holds when two answers are still open.

**Login from the wrong thread.** The original owner callback `C956C0` reaches the patched call `C956F5`, and `C95840` reaches
`C958CF`, also from a foreign thread. Both local entries now check the bootstrap thread first and return
`LocalConnectUnavailable`; the next tick of the owner starts the real job.

## Try it

`S7Patcher --local-config-server` starts the service. Each option includes those before it: `--syn-probe`,
`--connect-probe`, `--data-ack-probe`, `--data-crypto-probe`, `--local-login-probe`, `--local-keepalive-probe`,
`--local-catalogue-probe`. `--handshake-metadata` only looks. Ports: `--http-port` (9110) and `--udp-port` (0 = any free one);
`--seconds` 1 to 86400. LAN: `--lan-address` with `--content-id` and `--lan-peer` or `--lan-lobby`. Without a LAN address it
listens on loopback only.

## Open

- What a CONNECT with payload means; how several packets in one datagram are treated.
- Reliable control packets between DATA leave a gap in our receive order.
- The other methods of the service (`LoginWithS2SToken_V1`, `RenewWithTicket_V1`, `SecureConnectionProtocol`) are known by
  name only.
