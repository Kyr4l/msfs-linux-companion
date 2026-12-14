// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The NAV path: the level's rock (and the other subs: outposts, wrecks, ruins) on a 2 m grid, the sub's own hull (the convex outline
// the game collides with the level, docked subs included) plus a 3 m margin tested at each cell, A* between, then straightened. A
// distance field to the rock gives each place a clearance (hull outline to rock): A* pays for less than 10 m, so the path keeps to the
// middle of a tunnel, and straightening never takes it closer to the rock than A* did. Stops are moved to open water (6 m around the
// hull) within 60 m, room for divers. The snapshot is taken on the game's thread; the rest runs on a background thread, one job at a
// time, capped in size.
using Barotrauma;
using FarseerPhysics;
using Microsoft.Xna.Framework;
using Voronoi2;

namespace McduCompanion.Links;

public sealed class Planner : IDisposable
{
    public const float Cell = 200f;      // 2 m
    public const float Margin = 300f;    // 3 m
    public const float ComfortM = 10f;   // clearance under which a place costs more
    public const float StopClearM = 6f;  // clearance wanted around a stop
    private const int MaxCells = 4_000_000;  // with its search arrays and the distance field: about 55 MB at most, for one plan
    private const int MaxExpanded = 2_500_000;

    // ---- what the background thread works on (copied on the game's thread)
    // the level's rock as the last plan copied it (read only, shared by the planners: the level is not kept, only its key)
    private static Polygon[] cachedRock;
    private static string cachedRockKey = "";

    private sealed class Polygon
    {
        public Vector2 Translation, Centre;  // the cell's centre, in its own (untranslated) frame
        public Vector2[] A, B;               // edges
        public Vector2 Min, Max;             // world bounds
    }

    public sealed class Grid
    {
        public float X0, Y0, C = Cell;
        public int W, H;
        public byte[] Rock;  // 1: blocked
        public ushort[] Dist;  // distance to the rock, chamfer 3-4 (3 = one cell)
        public (int dx, int dy)[] Outline;  // the hull's outline, cells from its centre
        public float DistM(int x, int y) => x < 0 || y < 0 || x >= W || y >= H ? 0f : Dist[y * W + x] / 3f * C / 100f;
        // metres from the hull's outline, the sub centred on this cell, to the rock
        public float Clearance(int x, int y)
        {
            float best = float.MaxValue;
            foreach (var (dx, dy) in Outline) best = Math.Min(best, DistM(x + dx, y + dy));
            return best;
        }
        public bool Blocked(int x, int y) => x < 0 || y < 0 || x >= W || y >= H || Rock[y * W + x] != 0;
        public (int x, int y) CellOf(Vector2 p) => ((int)MathF.Floor((p.X - X0) / C), (int)MathF.Floor((p.Y - Y0) / C));
        public Vector2 Centre(int x, int y) => new(X0 + (x + 0.5f) * C, Y0 + (y + 0.5f) * C);
    }

    public sealed class Result
    {
        public List<Vector2> Path = new();
        public bool Reached;       // the goal itself, not the closest point to it
        public string Problem = "";
    }

    private CancellationTokenSource cancel;
    private Task<Result> job;
    public bool Busy => job != null && !job.IsCompleted;

    public Grid LastGrid { get; private set; }
    public (int dx, int dy)[] LastFootprint { get; private set; }
    private SpaceCache lastSpace;
    // Kept for the next search on the same grid (the dashed path's planner, which plans again every few seconds): A*'s arrays and
    // what the grid already knows of the hull's room.
    public bool KeepBuffers { get; init; }
    private float[] costBuf;
    private int[] fromBuf;

    // Starts a plan from the sub to the goal. Returns false while another one runs.
    public bool Start(Submarine sub, Vector2 goal, IEnumerable<Submarine> ignore = null)
    {
        if (Busy || Level.Loaded == null || sub == null) return false;
        var level = Level.Loaded;
        var skip = sub.GetConnectedSubs().Append(sub).Concat(ignore ?? Enumerable.Empty<Submarine>()).ToHashSet();

        // the level's rock: its cells copied once a level (thousands of them, on the game's thread), its extra walls (which can be
        // destroyed) each time
        var seen = new HashSet<VoronoiCell>();
        var polys = new List<Polygon>();
        string rockKey = level.Seed + "|" + level.Size.X + "x" + level.Size.Y;
        if (rockKey != cachedRockKey || cachedRock == null)
        {
            foreach (VoronoiCell c in level.GetAllCells()) AddCell(c);
            cachedRock = polys.ToArray();
            cachedRockKey = rockKey;
            polys.Clear();
        }
        polys.AddRange(cachedRock);
        void AddCell(VoronoiCell c)
        {
            if (c == null || c.CellType != CellType.Solid || c.Edges == null || c.Edges.Count < 3 || !seen.Add(c)) return;
            var p = new Polygon { Translation = c.Translation, Centre = c.Center - c.Translation, A = new Vector2[c.Edges.Count], B = new Vector2[c.Edges.Count] };
            Vector2 min = new(float.MaxValue), max = new(float.MinValue);
            for (int i = 0; i < c.Edges.Count; i++)
            {
                p.A[i] = c.Edges[i].Point1;
                p.B[i] = c.Edges[i].Point2;
                min = Vector2.Min(min, Vector2.Min(p.A[i], p.B[i]));
                max = Vector2.Max(max, Vector2.Max(p.A[i], p.B[i]));
            }
            p.Min = min + c.Translation;
            p.Max = max + c.Translation;
            polys.Add(p);
        }
        if (level.ExtraWalls != null) foreach (var w in level.ExtraWalls) if (w?.Cells != null) foreach (var c in w.Cells) AddCell(c);

        // the other subs: their hulls, as convex polygons in the world
        var hulls = new List<Vector2[]>();
        foreach (Submarine s in Submarine.Loaded)
        {
            if (s == null || skip.Contains(s) || s.HullVertices == null || s.HullVertices.Count < 3) continue;
            hulls.Add(s.HullVertices.Select(v => s.WorldPosition + ConvertUnits.ToDisplayUnits(v)).ToArray());
        }

        // our hull, docked subs included, relative to our position
        var own = new List<Vector2>();
        foreach (Submarine s in sub.GetConnectedSubs().Append(sub).Distinct())
        {
            if (s.HullVertices == null) continue;
            Vector2 off = s.WorldPosition - sub.WorldPosition;
            own.AddRange(s.HullVertices.Select(v => off + ConvertUnits.ToDisplayUnits(v)));
        }
        if (own.Count < 3) own.AddRange(new[] { new Vector2(-1000, -500), new Vector2(1000, -500), new Vector2(1000, 500), new Vector2(-1000, 500) });
        Vector2[] ownHull = ConvexHull(own);

        // the grid: the level, its start and end, and some water above
        float x0 = Math.Min(0, Math.Min(level.StartPosition.X, level.EndPosition.X)) - 10000f;
        float x1 = Math.Max(level.Size.X, Math.Max(level.StartPosition.X, level.EndPosition.X)) + 10000f;
        float y0 = Math.Min(Math.Min(0, level.BottomPos), Math.Min(sub.WorldPosition.Y, goal.Y)) - 5000f;
        float y1 = Math.Max(level.Size.Y, Math.Max(sub.WorldPosition.Y, goal.Y)) + 20000f;
        float cell = Cell;
        while ((double)(x1 - x0) / cell * ((y1 - y0) / cell) > MaxCells) cell *= 1.25f;  // a huge level: coarser
        Vector2 start = sub.WorldPosition;

        cancel = new CancellationTokenSource();
        var token = cancel.Token;
        job = Task.Run(() => Run(polys, hulls, ownHull, x0, y0, x1, y1, cell, start, goal, token), token);
        return true;
    }

    // Plans again on the last grid (the rock as it was then): only the search runs. False while another job runs or with no grid yet.
    public bool StartOnLastGrid(Vector2 start, Vector2 goal)
    {
        Grid grid = LastGrid;
        SpaceCache space = lastSpace;
        if (Busy || grid == null || space == null) return false;
        cancel = new CancellationTokenSource();
        var token = cancel.Token;
        job = Task.Run(() => Search(grid, space, start, goal, token), token);
        return true;
    }

    public bool TryTake(out Result result)
    {
        result = null;
        if (job == null || !job.IsCompleted) return false;
        result = job.IsCompletedSuccessfully ? job.Result : new Result { Problem = "PATH NOT FOUND" };
        job = null;
        return true;
    }

    public void Dispose()
    {
        try { cancel?.Cancel(); } catch { }
        job = null;
        LastGrid = null;
        LastFootprint = null;
        lastSpace = null;
        costBuf = null;
        fromBuf = null;
    }

    // ---------------------------------------------------------------- background thread

    private Result Run(List<Polygon> polys, List<Vector2[]> hulls, Vector2[] ownHull, float x0, float y0, float x1, float y1,
        float cell, Vector2 start, Vector2 goal, CancellationToken token)
    {
        var grid = new Grid { X0 = x0, Y0 = y0, C = cell, W = (int)Math.Ceiling((x1 - x0) / cell), H = (int)Math.Ceiling((y1 - y0) / cell) };
        grid.Rock = new byte[grid.W * grid.H];
        foreach (Polygon p in polys)
        {
            token.ThrowIfCancellationRequested();
            var (ax, ay) = grid.CellOf(p.Min);
            var (bx, by) = grid.CellOf(p.Max);
            for (int y = Math.Max(ay, 0); y <= Math.Min(by, grid.H - 1); y++)
                for (int x = Math.Max(ax, 0); x <= Math.Min(bx, grid.W - 1); x++)
                {
                    if (grid.Rock[y * grid.W + x] != 0) continue;
                    Vector2 a = grid.Centre(x, y) - p.Translation;
                    bool inside = true;
                    for (int i = 0; i < p.A.Length && inside; i++)
                        if (SegmentsCross(a, p.Centre, p.A[i], p.B[i])) inside = false;
                    if (inside) grid.Rock[y * grid.W + x] = 1;
                }
        }
        foreach (Vector2[] h in hulls)
        {
            Vector2 min = h.Aggregate(Vector2.Min), max = h.Aggregate(Vector2.Max);
            var (ax, ay) = grid.CellOf(min);
            var (bx, by) = grid.CellOf(max);
            for (int y = Math.Max(ay, 0); y <= Math.Min(by, grid.H - 1); y++)
                for (int x = Math.Max(ax, 0); x <= Math.Min(bx, grid.W - 1); x++)
                    if (InsideConvex(h, grid.Centre(x, y))) grid.Rock[y * grid.W + x] = 1;
        }

        grid.Dist = Chamfer(grid);
        grid.Outline = Outline(ownHull, grid.C);
        var foot = Footprint(ownHull, grid.C, Margin);
        var space = new SpaceCache(grid, foot);
        LastGrid = grid;
        LastFootprint = foot;
        lastSpace = space;
        costBuf = null;
        fromBuf = null;
        return Search(grid, space, start, goal, token);
    }

    private Result Search(Grid grid, SpaceCache space, Vector2 start, Vector2 goal, CancellationToken token)
    {
        var s = grid.CellOf(start);
        var g = grid.CellOf(goal);
        var result = new Result();
        if (!space.Free(s.x, s.y))
        {
            var near = space.Nearest(s.x, s.y, (int)(1500f / grid.C));  // squeezed against a wall: from the closest free cell
            if (near == null) return new Result { Problem = "NO ROOM TO MANOEUVRE" };
            s = near.Value;
        }
        bool reached = true;
        if (!space.Free(g.x, g.y) || space.Clearance(g.x, g.y) < StopClearM)
        {
            var near = space.Nearest(g.x, g.y, (int)(6000f / grid.C), StopClearM) ?? space.Nearest(g.x, g.y, (int)(6000f / grid.C));
            if (near == null) { reached = false; }
            else g = near.Value;
        }
        var cells = AStar(space, s, g, token, out bool found);
        if (!KeepBuffers) { costBuf = null; fromBuf = null; }
        if (!found) reached = false;
        if (cells.Count == 0) return new Result { Problem = "WPT NOT REACHABLE" };
        // straighten: a straight line replaces a stretch of A*'s cells when it passes no closer to the rock than they do (at most
        // the comfortable clearance is asked)
        var path = new List<Vector2> { grid.Centre(cells[0].x, cells[0].y) };
        var minAhead = new float[401];
        int i0 = 0;
        while (i0 < cells.Count - 1)
        {
            token.ThrowIfCancellationRequested();
            int last = Math.Min(cells.Count - 1, i0 + 400);
            float run = float.MaxValue;
            for (int j = i0 + 1; j <= last; j++) { run = Math.Min(run, space.Clearance(cells[j].x, cells[j].y)); minAhead[j - i0] = run; }
            int best = i0 + 1;
            for (int j = last; j > i0 + 1; j--)
                if (space.Line(cells[i0], cells[j], Math.Min(ComfortM, minAhead[j - i0]) - 0.5f)) { best = j; break; }
            path.Add(grid.Centre(cells[best].x, cells[best].y));
            i0 = best;
        }
        if (reached && Vector2.Distance(path[^1], goal) < grid.C * 2) path[^1] = goal;
        result.Path = path;
        result.Reached = reached;
        if (!reached) result.Problem = "WPT NOT REACHABLE";
        return result;
    }

    // Where the sub's centre may be: no rock under its hull (plus the margin). Worked out only for the cells A* looks at.
    public sealed class SpaceCache
    {
        private readonly Grid grid;
        private readonly (int dx, int dy)[] foot;
        private readonly byte[] state;  // 0 unknown, 1 free, 2 blocked
        private readonly byte[] clear;  // 0 unknown, else clearance in m + 1 (capped)
        public int W => grid.W;
        public int H => grid.H;
        public SpaceCache(Grid grid, (int dx, int dy)[] foot)
        {
            this.grid = grid;
            this.foot = foot;
            state = new byte[grid.W * grid.H];
            clear = new byte[grid.W * grid.H];
        }

        public float Clearance(int x, int y)
        {
            if (x < 0 || y < 0 || x >= grid.W || y >= grid.H) return 0;
            int i = y * grid.W + x;
            if (clear[i] == 0) clear[i] = (byte)(Math.Min(grid.Clearance(x, y), 250f) + 1f);
            return clear[i] - 1;
        }

        public bool Free(int x, int y)
        {
            if (x < 0 || y < 0 || x >= grid.W || y >= grid.H) return false;
            int i = y * grid.W + x;
            if (state[i] != 0) return state[i] == 1;
            bool free = true;
            foreach (var (dx, dy) in foot)
                if (grid.Blocked(x + dx, y + dy)) { free = false; break; }
            state[i] = free ? (byte)1 : (byte)2;
            return free;
        }

        public bool Line((int x, int y) a, (int x, int y) b, float needM = 0)
        {
            int n = Math.Max(Math.Abs(b.x - a.x), Math.Abs(b.y - a.y));
            for (int k = 1; k <= n; k++)
            {
                int x = a.x + (int)Math.Round((b.x - a.x) * (double)k / n), y = a.y + (int)Math.Round((b.y - a.y) * (double)k / n);
                if (!Free(x, y) || needM > 0 && Clearance(x, y) < needM) return false;
            }
            return true;
        }

        public (int x, int y)? Nearest(int cx, int cy, int radius, float needM = 0)
        {
            for (int r = 1; r <= radius; r++)
                for (int dy = -r; dy <= r; dy++)
                    for (int dx = -r; dx <= r; dx++)
                    {
                        if (Math.Max(Math.Abs(dx), Math.Abs(dy)) != r) continue;
                        if (Free(cx + dx, cy + dy) && (needM <= 0 || Clearance(cx + dx, cy + dy) >= needM)) return (cx + dx, cy + dy);
                    }
            return null;
        }
    }

    private List<(int x, int y)> AStar(SpaceCache space, (int x, int y) s, (int x, int y) g, CancellationToken token, out bool found)
    {
        found = false;
        int w = space.W, total = space.W * space.H;
        var open = new PriorityQueue<(int x, int y), float>();
        if (costBuf == null || costBuf.Length != total) { costBuf = new float[total]; fromBuf = new int[total]; }
        float[] cost = costBuf;
        int[] from = fromBuf;
        Array.Fill(cost, float.MaxValue);
        Array.Fill(from, -1);
        cost[s.y * w + s.x] = 0;
        open.Enqueue(s, H(s, g));
        (int x, int y) best = s;
        float bestH = H(s, g);
        int expanded = 0;
        while (open.Count > 0)
        {
            var c = open.Dequeue();
            if (c == g) { found = true; best = g; break; }
            if (++expanded > MaxExpanded) break;
            if ((expanded & 4095) == 0) token.ThrowIfCancellationRequested();
            float cc = cost[c.y * w + c.x];
            float hc = H(c, g);
            if (hc < bestH) { bestH = hc; best = c; }
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++)
                {
                    if (dx == 0 && dy == 0) continue;
                    var n = (x: c.x + dx, y: c.y + dy);
                    if (!space.Free(n.x, n.y)) continue;
                    if (dx != 0 && dy != 0 && (!space.Free(c.x + dx, c.y) || !space.Free(c.x, c.y + dy))) continue;  // no corner cutting
                    // close to the rock costs more (up to 5 x at the 3 m margin): the path keeps to open water where it can
                    float near = Math.Max(0f, ComfortM - space.Clearance(n.x, n.y)) / ComfortM;
                    float nc = cc + (dx != 0 && dy != 0 ? 1.4142f : 1f) * (1f + 4f * near);
                    int ni = n.y * w + n.x;
                    if (cost[ni] <= nc) continue;
                    cost[ni] = nc;
                    from[ni] = c.y * w + c.x;
                    open.Enqueue(n, nc + H(n, g));
                }
        }
        var path = new List<(int x, int y)>();
        var p = best;
        path.Add(p);
        for (int i = from[p.y * w + p.x]; i >= 0 && path.Count < total; i = from[i]) path.Add((i % w, i / w));
        path.Reverse();
        return path;
    }

    private static float H((int x, int y) a, (int x, int y) b)
    {
        int dx = Math.Abs(a.x - b.x), dy = Math.Abs(a.y - b.y);
        return Math.Max(dx, dy) + 0.4142f * Math.Min(dx, dy);
    }

    // ---------------------------------------------------------------- geometry

    // Distance to the nearest rock cell, chamfer 3-4 (two passes; the grid's edge is open water).
    private static ushort[] Chamfer(Grid g)
    {
        int w = g.W, h = g.H;
        var d = new ushort[w * h];
        for (int i = 0; i < d.Length; i++) d[i] = g.Rock[i] != 0 ? (ushort)0 : (ushort)60000;
        void Relax(int i, int x, int y, int add)
        {
            if (x < 0 || y < 0 || x >= w || y >= h) return;
            int v = d[y * w + x] + add;
            if (v < d[i]) d[i] = (ushort)v;
        }
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
            {
                int i = y * w + x;
                if (d[i] == 0) continue;
                Relax(i, x - 1, y, 3); Relax(i, x - 1, y - 1, 4); Relax(i, x, y - 1, 3); Relax(i, x + 1, y - 1, 4);
            }
        for (int y = h - 1; y >= 0; y--)
            for (int x = w - 1; x >= 0; x--)
            {
                int i = y * w + x;
                if (d[i] == 0) continue;
                Relax(i, x + 1, y, 3); Relax(i, x + 1, y + 1, 4); Relax(i, x, y + 1, 3); Relax(i, x - 1, y + 1, 4);
            }
        return d;
    }

    // The hull's outline as cells from its centre (each edge sampled every half cell).
    private static (int dx, int dy)[] Outline(Vector2[] hull, float cell)
    {
        var set = new HashSet<(int, int)>();
        for (int i = 0; i < hull.Length; i++)
        {
            Vector2 a = hull[i], b = hull[(i + 1) % hull.Length];
            int n = Math.Max(1, (int)MathF.Ceiling(Vector2.Distance(a, b) / (cell * 0.5f)));
            for (int k = 0; k <= n; k++)
            {
                Vector2 p = Vector2.Lerp(a, b, k / (float)n);
                set.Add(((int)MathF.Round(p.X / cell), (int)MathF.Round(p.Y / cell)));
            }
        }
        return set.ToArray();
    }

    public static (int dx, int dy)[] Footprint(Vector2[] hull, float cell, float margin)
    {
        Vector2 min = hull.Aggregate(Vector2.Min) - new Vector2(margin), max = hull.Aggregate(Vector2.Max) + new Vector2(margin);
        var list = new List<(int, int)>();
        for (int y = (int)MathF.Floor(min.Y / cell); y <= (int)MathF.Ceiling(max.Y / cell); y++)
            for (int x = (int)MathF.Floor(min.X / cell); x <= (int)MathF.Ceiling(max.X / cell); x++)
            {
                Vector2 p = new(x * cell, y * cell);
                if (InsideConvex(hull, p) || DistanceToPolygon(hull, p) <= margin + cell * 0.5f) list.Add((x, y));
            }
        return list.ToArray();
    }

    public static bool SegmentsCross(Vector2 a1, Vector2 a2, Vector2 b1, Vector2 b2)
    {
        float d = (a2.X - a1.X) * (b2.Y - b1.Y) - (a2.Y - a1.Y) * (b2.X - b1.X);
        if (Math.Abs(d) < 1e-6f) return false;
        float u = ((b1.X - a1.X) * (b2.Y - b1.Y) - (b1.Y - a1.Y) * (b2.X - b1.X)) / d;
        float v = ((b1.X - a1.X) * (a2.Y - a1.Y) - (b1.Y - a1.Y) * (a2.X - a1.X)) / d;
        return u >= 0 && u <= 1 && v >= 0 && v <= 1;
    }

    public static bool InsideConvex(Vector2[] poly, Vector2 p)
    {
        int sign = 0;
        for (int i = 0; i < poly.Length; i++)
        {
            Vector2 a = poly[i], b = poly[(i + 1) % poly.Length];
            float cross = (b.X - a.X) * (p.Y - a.Y) - (b.Y - a.Y) * (p.X - a.X);
            int s = Math.Sign(cross);
            if (s == 0) continue;
            if (sign == 0) sign = s;
            else if (s != sign) return false;
        }
        return true;
    }

    public static float DistanceToPolygon(Vector2[] poly, Vector2 p)
    {
        float best = float.MaxValue;
        for (int i = 0; i < poly.Length; i++)
        {
            Vector2 a = poly[i], b = poly[(i + 1) % poly.Length];
            Vector2 ab = b - a;
            float t = ab.LengthSquared() < 1e-6f ? 0 : MathHelper.Clamp(Vector2.Dot(p - a, ab) / ab.LengthSquared(), 0, 1);
            best = Math.Min(best, Vector2.Distance(p, a + ab * t));
        }
        return best;
    }

    // Smallest distance between two convex polygons (0 when they overlap).
    public static float Distance(Vector2[] a, Vector2[] b)
    {
        if (a.Any(p => InsideConvex(b, p)) || b.Any(p => InsideConvex(a, p))) return 0;
        float best = float.MaxValue;
        foreach (Vector2 p in a) best = Math.Min(best, DistanceToPolygon(b, p));
        foreach (Vector2 p in b) best = Math.Min(best, DistanceToPolygon(a, p));
        return best;
    }

    public static Vector2[] ConvexHull(List<Vector2> points)
    {
        var pts = points.Distinct().OrderBy(p => p.X).ThenBy(p => p.Y).ToList();
        if (pts.Count < 3) return pts.ToArray();
        var hull = new List<Vector2>();
        float Cross(Vector2 o, Vector2 a, Vector2 b) => (a.X - o.X) * (b.Y - o.Y) - (a.Y - o.Y) * (b.X - o.X);
        foreach (var p in pts) { while (hull.Count >= 2 && Cross(hull[^2], hull[^1], p) <= 0) hull.RemoveAt(hull.Count - 1); hull.Add(p); }
        int lower = hull.Count + 1;
        for (int i = pts.Count - 2; i >= 0; i--) { var p = pts[i]; while (hull.Count >= lower && Cross(hull[^2], hull[^1], p) <= 0) hull.RemoveAt(hull.Count - 1); hull.Add(p); }
        hull.RemoveAt(hull.Count - 1);
        return hull.ToArray();
    }

    // A sub's hull in the world.
    public static Vector2[] WorldHull(Submarine s)
    {
        if (s?.HullVertices == null || s.HullVertices.Count < 3)
        {
            Rectangle b = s?.Borders ?? Rectangle.Empty;
            Vector2 c = s?.WorldPosition ?? Vector2.Zero;
            return new[] { c + new Vector2(b.X, b.Y - b.Height), c + new Vector2(b.Right, b.Y - b.Height), c + new Vector2(b.Right, b.Y), c + new Vector2(b.X, b.Y) };
        }
        return s.HullVertices.Select(v => s.WorldPosition + ConvertUnits.ToDisplayUnits(v)).ToArray();
    }

    // Metres from the hull's outline to the rock with the sub at this centre, on the last grid. Null: no grid yet.
    public float? ClearanceAt(Vector2 centre)
    {
        Grid g = LastGrid;
        if (g?.Dist == null || g.Outline == null) return null;
        var (x, y) = g.CellOf(centre);
        return g.Clearance(x, y);
    }

    // Whether the hull (relative points) fits at the given centre on the last grid, margin included. Null: no grid yet.
    public bool? Fits(Vector2 centre)
    {
        Grid g = LastGrid;
        var foot = LastFootprint;
        if (g == null || foot == null) return null;
        var (x, y) = g.CellOf(centre);
        foreach (var (dx, dy) in foot) if (g.Blocked(x + dx, y + dy)) return false;
        return true;
    }
}
