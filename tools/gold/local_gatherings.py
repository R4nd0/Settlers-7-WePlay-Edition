"""Disposable Gold registrations and own-host participation; no peer/game admission.

Title fields are retained only in memory. Client-supplied principal/member
fields never establish authority. Explicit peer-laboratory discovery publishes
eligible local host records; content and simulation admission remain excluded.
"""
from dataclasses import dataclass, replace
from collections import Counter

from gathering_codec import SessionGathering, decode

MAX_PLAYERS = 8  # lobby_directory.MAX_MEMBERS: this service runs without the launcher's files


@dataclass(frozen=True)
class Registration:
    identifier: int
    owner: object
    principal: int
    value: SessionGathering
    participating: bool = False
    host_claimed: bool = False
    released: bool = False


class LocalGatherings:
    def __init__(self, *, discovery=False):
        if type(discovery) is not bool:
            raise ValueError("Expected explicit local discovery mode")
        self.discovery = discovery
        self.records: dict[int, Registration] = {}
        self.next_identifier = 1
        self.rejections = Counter()

    def catalogue(self, offset, count, version, now):
        if (not self.discovery or type(offset) is not int or not 0 <= offset <= 4096
                or type(count) is not int or not 0 <= count <= 20
                or type(version) is not int or version != 16):
            raise ValueError("Unsupported local session query")
        values = []
        for record in sorted(self.records.values(), key=lambda item: item.identifier):
            value = record.value
            maximum, opened, ai, private, title_version, _template = value.words
            if (record.released or not record.participating or not record.host_claimed
                    or not getattr(record.owner, "connected", False)
                    or not getattr(record.owner, "registered", False)
                    or getattr(record.owner, "closed", True)
                    or getattr(record.owner, "expires", 0) <= now
                    or title_version != version or not 2 <= maximum <= MAX_PLAYERS
                    or not 0 < opened < maximum or ai > maximum or private
                    or value.strings[2] != "InLobby"
                    or any(not value.strings[index] for index in (0, 1, 3))):
                continue
            values.append(value)
        return tuple(values[offset:offset + count])

    def session_urls(self, identifier, now):
        record = self.records.get(identifier)
        if record is None or record.value not in self.catalogue(0, 20, 16, now):
            raise ValueError("Local session unavailable")
        # This URL was minted by the authenticated backend registration from
        # its observed loopback source, never copied from title/request data.
        url = getattr(record.owner, "public_url", None)
        if not url:
            raise ValueError("Local host endpoint unavailable")
        return (url,)

    def catalogue_by_ids(self, identifiers, version, now):
        if (not isinstance(identifiers, tuple) or len(identifiers) > 20
                or any(type(item) is not int or not 0 < item <= 0xffffffff for item in identifiers)
                or len(set(identifiers)) != len(identifiers)):
            raise ValueError("Invalid local session identifiers")
        visible = {value.base.words[0]: value for value in self.catalogue(0, 20, version, now)}
        return tuple(visible[item] for item in identifiers if item in visible)

    def get_visible(self, owner, identifier, now):
        record = self.records.get(identifier)
        if record is None:
            raise ValueError("Local session unavailable")
        if record.owner is owner:
            return record.value
        values = self.catalogue_by_ids((identifier,), 16, now)
        if not values:
            raise ValueError("Local session unavailable")
        return values[0]

    def principal_urls(self, principal, now):
        # Only a currently published host may be resolved by another launch.
        # The registration's authenticated owner supplies both PID and URL.
        records = [record for record in self.records.values() if record.principal == principal]
        if len(records) != 1:
            raise ValueError("Local host unavailable")
        return self.session_urls(records[0].identifier, now)

    def create(self, owner, principal, data, reader_type):
        try:value = decode(data, reader_type)
        except ValueError as error:
            reasons={'Gathering record bound':'record_bound','Gathering string bound':'string_bound',
                'Unsupported gathering class':'class','Gathering body bound':'body_bound',
                'Trailing arguments':'trailing','Truncated argument':'truncated',
                'Gathering string terminator':'terminator','Gathering stream length mismatch':'stream_length',
                'Noncanonical gathering boolean':'boolean'}
            self.rejections['schema_'+reasons.get(str(error),'other')] += 1
            raise
        previous = [record for record in self.records.values() if record.owner is owner]
        # Fixed reason counters distinguish native registration failures without
        # retaining arguments, IDs, strings, exceptions or packet payloads.
        reason = ('principal' if owner is None or type(principal) is not int or not 0 < principal <= 0x7fffffff
            else 'class' if not isinstance(value, SessionGathering)
            else 'matchmaking' if value.matchmaking_word is not None
            else 'initial_identifier' if value.base.words[0] != 0
            else 'capacity' if len(self.records) - len(previous) >= 8
            else 'previous_owner' if any(not record.released or record.principal != principal for record in previous)
            else 'identifier_exhausted' if self.next_identifier > 0xffffffff else None)
        if reason is not None:
            self.rejections[reason] += 1
            raise ValueError("Registration not eligible")
        identifier = self.next_identifier
        # Native A89360 compares Gathering+0xc with the authenticated backend
        # principal. A client-provided host is never authoritative; only the
        # later owned participation/host-control transition establishes it.
        base = replace(value.base, words=(identifier, value.base.words[1], 0)
            + value.base.words[3:])
        record = Registration(identifier, owner, principal, replace(value, base=base))
        # Gold leaves through 21/12 and may immediately register another map
        # without deleting the old object. Retire only explicitly released own
        # records, after the complete new request and allocation are validated.
        for prior in previous:
            del self.records[prior.identifier]
        self.records[identifier] = record
        self.next_identifier += 1
        return identifier

    def remove(self, owner, identifier):
        record = self.records.get(identifier)
        if record is None or record.owner is not owner:
            return False
        del self.records[identifier]
        return True

    def remove_owner(self, owner):
        for identifier in [key for key, record in self.records.items() if record.owner is owner]:
            del self.records[identifier]

    def participate(self, owner, identifier, present):
        record = self.records.get(identifier)
        if record is None or record.owner is not owner or (present and record.released):
            return False
        value = record.value
        if not present:
            value = replace(value, base=replace(value.base,
                words=value.base.words[:2] + (0,) + value.base.words[3:]))
        self.records[identifier] = replace(record, value=value, participating=present,
            host_claimed=record.host_claimed if present else False, released=not present)
        return True

    def claim_host(self, owner, identifier):
        record = self.records.get(identifier)
        if record is None or record.owner is not owner or not record.participating:
            raise ValueError("Host registration not owned")
        base = replace(record.value.base,
            words=record.value.base.words[:2] + (record.principal,) + record.value.base.words[3:])
        self.records[identifier] = replace(record, value=replace(record.value, base=base),
            host_claimed=True)

    def get_owned(self, owner, identifier):
        record = self.records.get(identifier)
        if record is None or record.owner is not owner:
            raise ValueError("Registration not owned")
        return record.value

    def update(self, owner, data, reader_type):
        value = decode(data, reader_type)
        if not isinstance(value, SessionGathering) or value.matchmaking_word is not None:
            raise ValueError("Unsupported registration update")
        record = self.records.get(value.base.words[0])
        if (record is None or record.owner is not owner or not record.participating
                or not record.host_claimed or value.base != record.value.base):
            raise ValueError("Registration update not owned")
        # Only the mapped title attributes may change. Base authority, record
        # ownership and participation never come from the update payload.
        self.records[record.identifier] = replace(record, value=value)
