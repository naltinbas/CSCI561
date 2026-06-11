import sys
import math
import heapq
# import time
from collections import defaultdict, deque


# ----------------------------
# Input parsing
# ----------------------------
def parse_input(filename):
    with open(filename) as f:
        lines = [l.strip() for l in f if l.strip()]

    i = 0
    algo = lines[i]; i += 1
    energy_limit = int(lines[i]); i += 1
    momentum_limit = int(lines[i]); i += 1
    N = int(lines[i]); i += 1

    coords = {}
    start = goal = None
    for _ in range(N):
        name, x, y, z = lines[i].split()
        i += 1
        coords[name] = (int(x), int(y), int(z))
        if name == "start":
            start = name
        elif name == "goal":
            goal = name

    M = int(lines[i]); i += 1
    adj = defaultdict(list)
    for _ in range(M):
        a, b = lines[i].split()
        i += 1
        adj[a].append(b)
        adj[b].append(a)

    return algo, energy_limit, momentum_limit, coords, adj, start, goal


# ----------------------------
# Distance functions
# ----------------------------
def dist2(a, b, coords):
    x1, y1, _ = coords[a]
    x2, y2, _ = coords[b]
    return math.hypot(x1 - x2, y1 - y2)

def dist3(a, b, coords):
    x1, y1, z1 = coords[a]
    x2, y2, z2 = coords[b]
    return math.sqrt((x1 - x2) ** 2 + (y1 - y2) ** 2 + (z1 - z2) ** 2)


# ----------------------------
# Energy / momentum transition
# ----------------------------
def transition(u, v, momentum, coords, energy_limit, momentum_limit):
    z1 = coords[u][2]
    z2 = coords[v][2]
    dz = z2 - z1

    # downhill
    if dz <= 0:
        return True, min(momentum_limit, momentum + (-dz))

    # uphill
    if dz <= energy_limit + momentum:
        remaining = momentum - dz
        return True, remaining if remaining > 0 else 0

    return False, None


# ----------------------------
# Path reconstruction
# ----------------------------
def reconstruct(parent, end_state):
    path = []
    cur = end_state
    while cur:
        path.append(cur[0])
        cur = parent[cur]
    return path[::-1]


# ----------------------------
# BFS
# ----------------------------
def bfs(start, goal, adj, coords, energy_limit, momentum_limit):
    q = deque([(start, 0)])
    parent = {(start, 0): None}

    while q:
        u, m = q.popleft()
        if u == goal:
            return reconstruct(parent, (u, m)), float(len(reconstruct(parent, (u, m))) - 1)

        for v in adj[u]:
            ok, nm = transition(u, v, m, coords, energy_limit, momentum_limit)
            if not ok:
                continue
            state = (v, nm)
            if state not in parent:
                parent[state] = (u, m)
                q.append(state)
    return None, None


# ----------------------------
# UCS / A*
# ----------------------------
def dijkstra(start, goal, adj, coords, energy_limit, momentum_limit, cost_fn, heuristic=None):
    pq = [(heuristic(start) if heuristic else 0.0, 0.0, start, 0)]
    best = {(start, 0): 0.0}
    parent = {(start, 0): None}

    while pq:
        f, g, u, m = heapq.heappop(pq)
        if g != best.get((u, m)):
            continue

        if u == goal:
            return reconstruct(parent, (u, m)), g

        for v in adj[u]:
            ok, nm = transition(u, v, m, coords, energy_limit, momentum_limit)
            if not ok:
                continue

            ng = g + cost_fn(u, v)
            state = (v, nm)
            if ng < best.get(state, float("inf")):
                best[state] = ng
                parent[state] = (u, m)
                h = heuristic(v) if heuristic else 0.0
                heapq.heappush(pq, (ng + h, ng, v, nm))
    return None, None


# ----------------------------
# Main
# ----------------------------
def main():
    # t0 = time.perf_counter()

    algo, energy_limit, momentum_limit, coords, adj, start, goal = parse_input("input.txt")
    # t1 = time.perf_counter()

    path = None
    cost = None

    if algo == "BFS":
        path, cost = bfs(start, goal, adj, coords, energy_limit, momentum_limit)

    elif algo == "UCS":
        path, cost = dijkstra(
            start, goal, adj, coords, energy_limit, momentum_limit,
            cost_fn=lambda a, b: dist2(a, b, coords)
        )

    elif algo == "A*":
        path, cost = dijkstra(
            start, goal, adj, coords, energy_limit, momentum_limit,
            cost_fn=lambda a, b: dist3(a, b, coords),
            heuristic=lambda n: dist3(n, goal, coords)
        )

    # t2 = time.perf_counter()

    with open("output.txt", "w") as f:
        if path is None:
            f.write("FAIL")
        else:
            f.write(" ".join(path))

    # t3 = time.perf_counter()

    # timing info (printed to stdout, NOT output.txt)
    # print(f"Optimal cost: {cost}")
    # print(f"Parse time:  {t1 - t0:.6f}s")
    # print(f"Search time: {t2 - t1:.6f}s")
    # print(f"Write time:  {t3 - t2:.6f}s")
    # print(f"Total time:  {t3 - t0:.6f}s")


if __name__ == "__main__":
    main()