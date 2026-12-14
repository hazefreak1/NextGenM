#!/usr/bin/env python3
# UDP proxy for tests: drops a share of the packets in both directions and
# delays 10 % by 30 ms (reordering). Used by scripts/interop-test.sh.
#   lossy_proxy.py <listen port> <server port> <loss 0..1> <seconds> [dump file]
# With a dump file every datagram is also written there (to check that
# nothing readable goes over the wire).
import random, select, socket, sys, time
listen_port, server_port, loss = int(sys.argv[1]), int(sys.argv[2]), float(sys.argv[3])
dump = open(sys.argv[5], "wb") if len(sys.argv) > 5 else None
random.seed(7)
front = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); front.bind(("127.0.0.1", listen_port))
backs = {}  # client addr -> socket to server
stats = {"in": 0, "dropped": 0}
delayed = []
end = time.time() + float(sys.argv[4])
while time.time() < end:
    socks = [front] + list(backs.values())
    r, _, _ = select.select(socks, [], [], 0.005)
    now = time.time()
    for s in r:
        data, addr = s.recvfrom(2048)
        stats["in"] += 1
        if dump: dump.write(data); dump.flush()
        if random.random() < loss:
            stats["dropped"] += 1
            continue
        if s is front:
            b = backs.get(addr)
            if b is None:
                b = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); b.bind(("127.0.0.1", 0)); backs[addr] = b
            target = (b, ("127.0.0.1", server_port))
        else:
            client = next(a for a, b in backs.items() if b is s)
            target = (front, client)
        # 10% arrive 30 ms late (reordering)
        if random.random() < 0.1: delayed.append((now + 0.03, target, data))
        else: target[0].sendto(data, target[1])
    for item in [d for d in delayed if d[0] <= now]:
        item[1][0].sendto(item[2], item[1][1]); delayed.remove(item)
print("proxy: %d packets, %d dropped (%.0f%%)" % (stats["in"], stats["dropped"], 100.0 * stats["dropped"] / max(1, stats["in"])))
