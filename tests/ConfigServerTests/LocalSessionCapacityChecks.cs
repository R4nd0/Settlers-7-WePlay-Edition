using System.Buffers.Binary;
using System.Text;
using S7Patcher.Source;

internal static class LocalSessionCapacityChecks
{
    internal static int Run()
    {
        int checks = 0;
        void Check(bool result, string label) { if (!result) throw new Exception(label); ++checks; }
        byte[] Number(string name, long value)
        {
            byte[] bytes = new byte[8]; BinaryPrimitives.WriteInt64LittleEndian(bytes, value);
            return [.. LocalSessionSearchChecks.Ddl(name), 6, .. bytes];
        }
        byte[] Slots(long free, long maximum = 4) => LocalSessionUpdateChecks.Map(
            Number("settlers_free_slots", free), Number("settlers_max_slots", maximum));
        string FreeKey = Convert.ToHexString("settlers_free_slots"u8);
        using var host = RegisteredHostChecks.CreateRegistered();
        var guests = Enumerable.Range(0, 4).Select(_ => RegisteredHostChecks.CreateRegistered()).ToArray();
        object owner = new(); var visitors = Enumerable.Range(0, 4).Select(_ => new object()).ToArray();
        try
        {
            using var registry = new LocalSessionRegistry(catalogueProbe: true);
            Check(registry.TryCreate(owner, host, LocalSessionCatalogueChecks.PublicBody(), out uint id, out _), "capacity host fixture");
            long ReadFree()
            {
                Check(registry.TryCopyLiveSession(new object(), "invented-space"u8, id, out var snapshot), "capacity snapshot");
                using (snapshot) return BinaryPrimitives.ReadInt64LittleEndian(snapshot.Metadata.Attributes[FreeKey].AsSpan(1));
            }
            bool Join(int index) => LocalSessionJoinCodec.TryReply(LocalSessionJoinChecks.Request(LocalSessionJoinChecks.Body(id:id)),
                registry, visitors[index], guests[index], out _, out _);
            bool Confirm(int index) => registry.TryConfirmJoin(visitors[index], guests[index], LocalJoinSuccessChecks.Body(id:id), out _);
            bool Update(long free) => registry.TryUpdate(owner, LocalSessionUpdateChecks.Body(id, attributes:Slots(free)), out _);
            for (int index = 0; index < 3; ++index)
            {
                Check(Join(index), "each of three guests can reserve a map slot");
                Check(Confirm(index) && Confirm(index), "confirmation/reconfirmation is idempotent");
                Check(Update(2 - index), "ordered host free-slot update after each confirmed guest");
                Check(ReadFree() == 2 - index, "confirmed human not subtracted twice from host report");
            }
            Check(!Join(3), "fourth guest rejected on four-player map");
            Check(Update(3) && ReadFree() == 0 && !Join(3), "even high host report cannot exceed absolute human/map cap");
            Check(registry.TryLeave(visitors[1], LocalSessionLeaveChecks.Body(id), out _), "confirmed guest leaves");
            Check(!registry.TryLeave(visitors[1], LocalSessionLeaveChecks.Body(id), out _), "duplicate leave cannot release twice");
            Check(Update(1) && ReadFree() == 1 && Join(3), "host follow-up frees exactly one slot for replacement guest");
            Check(ReadFree() == 0, "unconfirmed replacement reserves one slot");
            Check(!registry.TryLeave(new object(), LocalSessionLeaveChecks.Body(id), out _) && ReadFree() == 0,
                "foreign leave cannot release reservation");
            registry.RemoveOwner(visitors[3]); registry.RemoveOwner(visitors[3]);
            Check(ReadFree() == 1 && Join(3), "transport cleanup is idempotent and permits rejoin");
            Check(Confirm(3), "replacement can complete normally");
            Check(registry.TryLeave(owner, LocalSessionLeaveChecks.Body(id), out _) && registry.Count == 0,
                "host leave clears only its complete lobby");
            Check(registry.TryCreate(owner, host, LocalSessionCatalogueChecks.PublicBody(), out uint rehost, out _) && rehost != id,
                "same connection can rehost after return to browser");
            Check(!registry.TryConfirmJoin(visitors[0], guests[0], LocalJoinSuccessChecks.Body(id:id), out _), "old confirmation cannot enter replacement lobby");

            // Field report 2027-01-01: on maps for more than four players every join was refused as "no free slot".
            foreach (int seats in new[] { 5, 6, 8 })
            {
                var eight = Enumerable.Range(0, seats).Select(_ => RegisteredHostChecks.CreateRegistered()).ToArray();
                try
                {
                    using var large = new LocalSessionRegistry(catalogueProbe: true);
                    Check(large.TryCreate(owner, host, LocalSessionCatalogueChecks.PublicBody(), out uint largeId, out _)
                        && large.TryUpdate(owner, LocalSessionUpdateChecks.Body(largeId, attributes:Slots(seats - 1, seats)), out _),
                        $"{seats}-player map fixture");
                    for (int index = 0; index < seats - 1; ++index)
                    {
                        object visitor = new();
                        Check(LocalSessionJoinCodec.TryReply(LocalSessionJoinChecks.Request(LocalSessionJoinChecks.Body(id:largeId)),
                                large, visitor, eight[index], out _, out string why)
                            && large.TryConfirmJoin(visitor, eight[index], LocalJoinSuccessChecks.Body(id:largeId), out _),
                            $"guest {index + 1} joins a {seats}-player map ({why})");
                        Check(large.TryUpdate(owner, LocalSessionUpdateChecks.Body(largeId,
                            attributes:Slots(seats - 2 - index, seats)), out _), $"{seats}-player host update");
                    }
                    Check(!large.TryJoin(new object(), eight[seats - 1], LocalSessionJoinChecks.Body(id:largeId), _ => [1], out _, out _),
                        $"a {seats}-player map is full with {seats} people");
                }
                finally { foreach (var guest in eight) guest.Dispose(); }
            }
            using (var nine = new LocalSessionRegistry(catalogueProbe: true))
                Check(nine.TryCreate(owner, host, LocalSessionCatalogueChecks.PublicBody(), out uint nineId, out _)
                    && nine.TryUpdate(owner, LocalSessionUpdateChecks.Body(nineId, attributes:Slots(8, 9)), out _)
                    && !nine.TryJoin(visitors[0], guests[0], LocalSessionJoinChecks.Body(id:nineId), _ => [1], out _, out _),
                    "more than eight seats stay refused");

            // An authoritative later host update may free an AI/closed slot.
            using var ai = new LocalSessionRegistry(catalogueProbe: true);
            Check(ai.TryCreate(owner, host, LocalSessionCatalogueChecks.PublicBody(), out uint aiId, out _)
                && ai.TryUpdate(owner, LocalSessionUpdateChecks.Body(aiId, attributes:Slots(1)), out _), "two AI slots fixture");
            Check(ai.TryJoin(visitors[0], guests[0], LocalSessionJoinChecks.Body(id:aiId), _ => [1], out _, out _)
                && ai.TryConfirmJoin(visitors[0], guests[0], LocalJoinSuccessChecks.Body(id:aiId), out _), "one available human joins");
            Check(ai.TryUpdate(owner, LocalSessionUpdateChecks.Body(aiId, attributes:Slots(0)), out _), "host reports full human/AI map");
            Check(!ai.TryJoin(visitors[1], guests[1], LocalSessionJoinChecks.Body(id:aiId), _ => [1], out _, out _), "AI occupied slot cannot be reserved");
            Check(ai.TryUpdate(owner, LocalSessionUpdateChecks.Body(aiId, attributes:Slots(1)), out _)
                && ai.TryJoin(visitors[1], guests[1], LocalSessionJoinChecks.Body(id:aiId), _ => [1], out _, out _),
                "ordered AI removal allows another human without rehosting");

            long now = 1000;
            using var stalled = new LocalSessionRegistry(catalogueProbe: true, clock: () => now);
            Check(stalled.TryCreate(owner, host, LocalSessionCatalogueChecks.PublicBody(), out uint stalledId, out _),
                "stalled reservation fixture");
            bool Reserve(int index) => stalled.TryJoin(visitors[index], guests[index],
                LocalSessionJoinChecks.Body(id:stalledId), _ => [1], out _, out _);
            bool Complete(int index) => stalled.TryConfirmJoin(visitors[index], guests[index],
                LocalJoinSuccessChecks.Body(id:stalledId), out _);
            Check(Reserve(0) && Complete(0) && Reserve(1) && Reserve(2), "confirmed player and unfinished joins occupy capacity");
            now += 119_999;
            Check(!Reserve(3), "a live incomplete join is not displaced early");
            ++now;
            Check(Reserve(3), "abandoned in-game join reservation kept the lobby full");
            Check(Complete(0) && !Complete(1), "confirmed player stays and an old incomplete join cannot confirm");
            now += 120_000;
            stalled.ExpirePendingJoins();
            Check(stalled.TryCopyLiveSession(new object(), "invented-space"u8, stalledId, out var remaining),
                "idle maintenance keeps the room");
            using (remaining) Check(remaining.PendingProfiles.Count == 0 && remaining.ConfirmedProfiles.Count == 1,
                "idle maintenance clears only abandoned reservations");
        }
        finally { foreach (var guest in guests) guest.Dispose(); }
        return checks;
    }
}
