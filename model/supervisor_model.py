"""Reference model of the supervision rules in core/dm_supervisor.c.

It runs the files in tests/vectors on any machine with Python 3. The C core is
held to the same files by tests/test_vectors.c.
"""

NAME_MAX = 32
CLIENTS_MAX = 32
INTERVAL_MAX = 3600000  # ms, one hour; same as DM_INTERVAL_MAX


class Supervisor:
    def __init__(self, now_ms=0, grace_ms=0):
        self.grace_end = now_ms + grace_ms
        self.required = []
        self.clients = {}  # name -> [interval_ms, deadline_ms]
        self.failure = None  # (culprit, reason)

    def require(self, name):
        self.required.append(name)

    def _latch(self, name, reason):
        if self.failure is None:
            self.failure = (name, reason)

    def _evaluate(self, now):
        if self.failure:
            return
        overdue = [(due, name, "missed")
                   for name, (_, due) in self.clients.items() if now > due]
        if now > self.grace_end:
            absent = [n for n in self.required if n not in self.clients]
            if absent:
                overdue.append((self.grace_end, absent[0], "absent"))
        if overdue:
            # earliest first; on a tie a missed client before an absent one,
            # then by name
            _, name, reason = min(
                overdue, key=lambda i: (i[0], i[2] == "absent", i[1]))
            self._latch(name, reason)

    @staticmethod
    def _name_ok(name):
        return 0 < len(name.encode()) < NAME_MAX

    def register(self, name, interval_ms, now):
        self._evaluate(now)
        if self.failure:
            return "failed"
        if (not self._name_ok(name) or interval_ms == 0
                or interval_ms > INTERVAL_MAX):
            return "invalid"
        if name in self.clients:
            return "duplicate"
        if len(self.clients) >= CLIENTS_MAX:
            return "full"
        self.clients[name] = [interval_ms, now + interval_ms]
        return "ok"

    def _lookup(self, name, now):
        self._evaluate(now)
        if self.failure:
            return "failed"
        if not self._name_ok(name):
            return "invalid"
        return "ok" if name in self.clients else "unknown"

    def beat(self, name, now):
        result = self._lookup(name, now)
        if result == "ok":
            client = self.clients[name]
            client[1] = now + client[0]
        return result

    def unregister(self, name, now):
        result = self._lookup(name, now)
        if result != "ok":
            return result
        if name in self.required:
            return "required"
        del self.clients[name]
        return "ok"

    def died(self, name, now):
        result = self._lookup(name, now)
        if result == "ok":
            self._latch(name, "died")
        return result

    def check(self, now):
        self._evaluate(now)
        return self.failure

    def next_deadline(self):
        if self.failure:
            return None
        due = [deadline for _, deadline in self.clients.values()]
        if any(n not in self.clients for n in self.required):
            due.append(self.grace_end)
        return min(due) if due else None
