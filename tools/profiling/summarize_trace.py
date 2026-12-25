#!/usr/bin/env python3
"""Посекундная сводка по записи Tracy (.tracy) для анализа нагрузок.

Использование:
    python3 tools/profiling/summarize_trace.py <файл.tracy> [--csvexport путь/к/tracy-csvexport] [--out папка]

Результат (в папке --out, по умолчанию рядом с .tracy):
    <имя>_per_second.csv   — таблица по секундам, по одной строке на секунду сессии
    <имя>_summary.md       — краткая сводка, таблица по секундам, список пиков кадров

Как читать колонки:
    Все «_ms» — суммарное время зон, НАЧАВШИХСЯ в эту секунду.
    Вложенные зоны включены в родительские; складывать колонки нельзя.
    Логика мира может работать в simulation-потоке; фоновые потоки перекрываются,
    поэтому суммарное время зоны по потокам может быть больше 1000 мс в секунду.
Скрипт не зависит от сторонних пакетов Python.
"""
import argparse
import array
import collections
import csv
import pathlib
import re
import subprocess
import sys

# Колонка -> точное имя зоны в Tracy (см. documentation/MEASUREMENT_PLAN.md, методика профилирования).
MAIN_ZONES = {
    "render_ms": "App::render (state render)",
    "update_ms": "App::update (state update)",
    "input_ms": "App::handle_input",
    "present_ms": "Frame tail: GPU present (swap)",
    "mesher_ms": "submit: GPU mesher dispatch (greedy+misc)",
    "draw_ms": "Renderer::draw_gpu_kind",
    "hiz_ms": "Renderer::build_gpu_hiz",
    "player_pos_ms": "ChunkMgr::update_player_position",
    "enqueue_mesh_ms": "ChunkMgr::enqueue_mesh_rebuild",
    "collect_chunks_ms": "ChunkMgr::collect_finished_chunks",
    "light_scan_ms": "apply: liquid scan and light arrival",
    "sky_light_ms": "ChunkMgr::recompute_sky_lighting",
    "fluid_ms": "Fluid::update",
    "mobs_ms": "Mobs::update_frame",
    # Подзоны постановки мешера (части enqueue_mesh_ms): где именно уходит время.
    "enq_snapshot_ms": "enqueue: snapshot of own grids",
    "enq_faces_ms": "enqueue: 6 neighbour faces",
    "enq_ring_ms": "enqueue: ring (AO edges+corners)",
    "enq_push_ms": "enqueue: push job + wake workers",
}
# World ownership can run on the simulation thread; do not filter these by Frame thread.
WORKER_ZONES = {
    "gen_ms": "Gen::generate_prepared_chunk_impl",
    "worker_mesh_ms": "ChunkWorker::build mesh",
    "mesh_prepare_ms": "MeshWorker::prepare GPU input",
    "queue_rebuild_ms": "Streaming::rebuild load queues",
    "gpu_queue_rebuild_ms": "Streaming::rebuild GPU queue",
    "chunk_changed_ms": "Streaming::player chunk changed",
    "reprioritize_gen_ms": "ChunkMgr::reprioritize_pending_jobs",
    "reprioritize_mesh_ms": "ChunkMgr::reprioritize_pending_meshes",
    "reprioritize_done_ms": "ChunkMgr::reprioritize_completed_meshes",
    "light_advance_ms": "LightSystem::advance",
    "light_arrival_ms": "LightSystem::finish arrival",
    "worker_light_ms": "LightWorker::initialize light",
    "disk_light_ms": "LightWorker::restore disk light",
    "initial_sky_ms": "ChunkWorker::initial skylight",
    "local_light_solve_ms": "LightWorker::solve local block light",
    "local_sky_ms": "ChunkMgr::local_sky_light",
    "local_block_ms": "ChunkMgr::local_block_light",
    "arrival_block_ms": "LightSystem::relight_block_light_new_chunks",
    "sky_seams_ms": "LightSystem::sky seams",
}
COUNT_ZONES = {
    "chunks_applied": "apply: insert chunk into table",
    "gen_chunks": "Gen::generate_prepared_chunk_impl",
}
# Строки "[GPUSTAT] ..." из game.log: GPU-время по фазам кадра и мешера (Renderer::poll_gpu_phase_timers).
# Значения с суффиксом _ms складываются по секундам, *_max_ms берётся максимумом, остальные — последнее значение.
GPU_SUM_KEYS = ["gpu_frame_ms", "gpu_prepare_ms", "gpu_mesher_ms", "mesher_batches", "mesher_chunks",
                "gpu_opaque_ms", "gpu_hiz_ms", "gpu_flora_ms", "gpu_liquid_ms"]
GPU_MAX_KEYS = ["gpu_frame_max_ms", "gpu_mesher_max_ms"]
GPU_LAST_KEYS = ["ms_per_chunk", "pending_chunks", "batch_chunks"]
GPU_COLS = ["gpu_frame_ms", "gpu_frame_max_ms", "gpu_prepare_ms", "gpu_mesher_ms", "gpu_mesher_max_ms",
            "mesher_batches", "mesher_chunks", "ms_per_chunk", "gpu_opaque_ms", "gpu_hiz_ms", "gpu_flora_ms",
            "gpu_liquid_ms", "pending_chunks", "batch_chunks"]
GPUSTAT_RE = re.compile(r"\[GPUSTAT\]\s+(.*)")
GPUSTAT_KV = re.compile(r"(\w+)=(-?[\d.]+)")
FRAME_ZONE = "Frame"
TOP_LEVEL = ("App::render (state render)", "App::update (state update)",
             "App::handle_input", "Frame tail: GPU present (swap)", "Frame tail: window events (poll)")
SPIKE_MS = 100.0


def read_events(csvexport, trace):
    proc = subprocess.Popen([csvexport, "-u", str(trace)], stdout=subprocess.PIPE,
                            stderr=subprocess.DEVNULL, text=True, encoding="utf-8", errors="replace")
    reader = csv.reader(proc.stdout)
    header = next(reader, None)
    if header is None:  # csvexport ничего не выдал: пустая или повреждённая запись
        proc.wait()
        return
    idx = {k: header.index(k) for k in ("name", "ns_since_start", "exec_time_ns", "thread")}
    for row in reader:
        if len(row) < len(header):
            continue  # защита от экзотических имён с запятыми
        yield (row[idx["name"]], int(row[idx["ns_since_start"]]),
               int(row[idx["exec_time_ns"]]), row[idx["thread"]])
    proc.wait()


def read_gpustat(path):
    """Строки [GPUSTAT] из game.log: список словарей (frame — номер кадра главного цикла)."""
    rows = []
    if path is None or not pathlib.Path(path).is_file():
        return rows
    text = pathlib.Path(path).read_text(encoding="utf-8", errors="replace")
    for line in text.replace("\r", "\n").split("\n"):
        m = GPUSTAT_RE.search(line)
        if not m:
            continue
        kv = {k: float(v) for k, v in GPUSTAT_KV.findall(m.group(1))}
        if "frame" in kv:
            rows.append(kv)
    return rows


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("trace", type=pathlib.Path)
    ap.add_argument("--csvexport", default="tracy-csvexport")
    ap.add_argument("--out", type=pathlib.Path, default=None)
    ap.add_argument("--gamelog", type=pathlib.Path, default=None,
                    help="game.log с строками [GPUSTAT] — добавляет в таблицу колонки GPU-времени")
    args = ap.parse_args()

    trace = args.trace.resolve()
    out_dir = (args.out or trace.parent).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    stem = trace.stem

    # Stream into compact arrays: async frontend loops may produce millions of events.
    # Buckets use the export's whole-second origin so no per-event buffer is needed.
    frame_threads = collections.Counter()
    frame_starts_by_thread = collections.defaultdict(lambda: array.array("q"))
    frame_durations_by_thread = collections.defaultdict(lambda: array.array("q"))
    top_events_by_thread = collections.defaultdict(list)
    per_sec = collections.defaultdict(lambda: collections.defaultdict(float))
    counts = collections.defaultdict(lambda: collections.defaultdict(int))
    zone_samples = collections.defaultdict(lambda: array.array("d"))
    zone_threads = collections.defaultdict(set)
    zone_columns = {zone: col for col, zone in {**MAIN_ZONES, **WORKER_ZONES}.items()}
    zone_counts = {zone: col for col, zone in COUNT_ZONES.items()}
    first_ns = None
    last_ns = 0
    for name, start, dur, thread in read_events(args.csvexport, trace):
        ms = dur / 1e6
        zone_samples[name].append(ms)
        zone_threads[name].add(thread)
        first_ns = start if first_ns is None else min(first_ns, start)
        last_ns = max(last_ns, start + dur)
        sec = start // 1_000_000_000
        if name == FRAME_ZONE:
            frame_threads[thread] += 1
            frame_starts_by_thread[thread].append(start)
            frame_durations_by_thread[thread].append(dur)
        if name in TOP_LEVEL and ms >= 1.0:
            top_events_by_thread[thread].append((start, dur, name))
        col = zone_columns.get(name)
        if col is not None:
            per_sec[sec][col] += ms
        col = zone_counts.get(name)
        if col is not None:
            counts[sec][col] += 1
    if not frame_threads:
        sys.exit("В записи нет зон Frame — нечего суммировать (игра запускалась с Tracy?)")
    main_thread = frame_threads.most_common(1)[0][0]
    base = ((first_ns or 0) // 1_000_000_000) * 1_000_000_000
    offset = base // 1_000_000_000
    per_sec = {sec - offset: data for sec, data in per_sec.items()}
    counts = {sec - offset: data for sec, data in counts.items()}
    frame_starts = frame_starts_by_thread[main_thread]
    frame_durations = frame_durations_by_thread[main_thread]
    events_main_top = top_events_by_thread[main_thread]
    for start, dur in zip(frame_starts, frame_durations):
        sec = (start - base) // 1_000_000_000
        data = per_sec.setdefault(sec, collections.defaultdict(float))
        data["frames"] += 1
        data["frame_sum_ms"] += dur / 1e6
        data["frame_max_ms"] = max(data["frame_max_ms"], dur / 1e6)

    n_sec = (last_ns - base) // 1_000_000_000 + 1
    cols = ["t_s", "frames", "frame_avg_ms", "frame_max_ms", "render_ms", "update_ms", "input_ms",
            "present_ms", "mesher_ms", "draw_ms", "hiz_ms", "player_pos_ms", "enqueue_mesh_ms",
            "enq_snapshot_ms", "enq_faces_ms", "enq_ring_ms", "enq_push_ms",
            "collect_chunks_ms", "light_scan_ms", "sky_light_ms", "fluid_ms", "mobs_ms",
            "chunks_applied", "gen_chunks", "gen_ms"]

    cols += [col for col in WORKER_ZONES if col not in cols]

    # GPU-время из game.log: строку [GPUSTAT] относим к той секунде записи, где начался кадр с номером frame=.
    gpu_per_sec = collections.defaultdict(dict)
    gpu_lines = read_gpustat(args.gamelog)
    if gpu_lines and frame_starts:
        frame_starts = sorted(frame_starts)
        for kv in gpu_lines:
            idx = min(int(kv["frame"]), len(frame_starts) - 1)
            sec = (frame_starts[idx] - base) // 1_000_000_000
            acc = gpu_per_sec[sec]
            for k in GPU_SUM_KEYS:
                if k in kv:
                    acc[k] = acc.get(k, 0.0) + kv[k]
            for k in GPU_MAX_KEYS:
                if k in kv:
                    acc[k] = max(acc.get(k, 0.0), kv[k])
            for k in GPU_LAST_KEYS:
                if k in kv:
                    acc[k] = kv[k]
        cols += GPU_COLS
    rows = []
    for s in range(int(n_sec)):
        d = per_sec.get(s, {})
        c = counts.get(s, {})
        n = int(d.get("frames", 0))
        row = {"t_s": s, "frames": n,
               "frame_avg_ms": round(d.get("frame_sum_ms", 0) / n, 1) if n else 0,
               "frame_max_ms": round(d.get("frame_max_ms", 0), 1)}
        for col in MAIN_ZONES:
            row[col] = round(d.get(col, 0), 1)
        row["chunks_applied"] = c.get("chunks_applied", 0)
        row["gen_chunks"] = c.get("gen_chunks", 0)
        for col in WORKER_ZONES:
            row[col] = round(d.get(col, 0), 3)
        if gpu_per_sec:
            g = gpu_per_sec.get(s, {})
            for k in GPU_COLS:
                row[k] = round(g.get(k, 0), 2) if k == "ms_per_chunk" else round(g.get(k, 0), 1)
        rows.append(row)

    csv_path = out_dir / f"{stem}_per_second.csv"
    with csv_path.open("w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=cols)
        w.writeheader()
        w.writerows(rows)

    # Сводка по всей сессии.
    frame_ms = sorted(d / 1e6 for d in frame_durations)
    total_s = max(1e-9, (last_ns - base) / 1e9)
    lines = [f"# Сводка профиля: {stem}", "",
             f"- Длительность записи: {total_s:.1f} с",
             f"- Итераций Frame: {len(frame_ms)}, среднее время зоны: {sum(frame_ms)/max(1,len(frame_ms)):.3f} мс. "
             "При асинхронном рендере это не число показанных кадров и не FPS.",
             f"- Медиана зоны Frame: {frame_ms[len(frame_ms)//2]:.3f} мс, p95: {frame_ms[int(len(frame_ms)*0.95)]:.3f} мс, "
             f"максимум: {frame_ms[-1]:.1f} мс" if frame_ms else "- Кадров не найдено",
             f"- Итераций Frame длиннее {SPIKE_MS:.0f} мс: {sum(1 for x in frame_ms if x > SPIKE_MS)}", ""]

    # Inclusive timings: parents contain children and worker threads overlap.
    stats = []
    for name, samples in zone_samples.items():
        samples = sorted(samples)
        stats.append({"zone": name, "calls": len(samples), "total_ms": sum(samples),
                      "avg_ms": sum(samples) / len(samples),
                      "p50_ms": samples[len(samples)//2],
                      "p95_ms": samples[min(len(samples)-1, int(len(samples)*0.95))],
                      "max_ms": samples[-1], "threads": len(zone_threads[name])})
    stats.sort(key=lambda r: -r["total_ms"])
    stats_path = out_dir / f"{stem}_zones.csv"
    with stats_path.open("w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=list(stats[0]) if stats else ["zone"])
        writer.writeheader()
        writer.writerows(stats)
    lines += ["## Очереди, меш и освещение", "",
              "Inclusive wall time: вложенные зоны входят в родителей; потоки перекрываются. "
              "Суммировать строки как доли кадра нельзя. CPU mesh — подготовка входа, GPU mesh измеряется отдельно.", "",
              "| Зона | Вызовов | Всего, мс | Среднее, мс | p50, мс | p95, мс | Макс., мс | Потоков |",
              "|---|---:|---:|---:|---:|---:|---:|---:|"]
    selected = set(WORKER_ZONES.values()) | {MAIN_ZONES[k] for k in
        ("player_pos_ms", "enqueue_mesh_ms", "sky_light_ms", "light_scan_ms")}
    for r in stats:
        if r["zone"] in selected:
            lines.append(f"| {r['zone']} | {r['calls']} | {r['total_ms']:.3f} | {r['avg_ms']:.3f} | "
                         f"{r['p50_ms']:.3f} | {r['p95_ms']:.3f} | {r['max_ms']:.3f} | {r['threads']} |")
    lines += ["", f"Все зоны по суммарному времени: `{stats_path.name}`.", ""]

    # Пики: для каждого длинного кадра — какая верхнеуровневая часть заняла больше всего времени.
    spikes = [(s, d) for s, d in zip(frame_starts_by_thread[main_thread], frame_durations) if d / 1e6 > SPIKE_MS]
    if spikes:
        top_parts = sorted(events_main_top)
        lines += ["## Пики кадров", "", "| t, с | кадр, мс | главная часть | её время, мс |",
                  "|---:|---:|---|---:|"]
        for s, d in sorted(spikes, key=lambda x: -x[1])[:20]:
            t0, t1 = s, s + d
            inside = [(dur, name) for st, dur, name in top_parts if st >= t0 and st + dur <= t1]
            if inside:
                dur, name = max(inside)
                part, part_ms = name, dur / 1e6
            else:
                part, part_ms = "—", 0.0
            lines.append(f"| {(s-base)/1e9:.2f} | {d/1e6:.1f} | {part} | {part_ms:.1f} |")
        lines.append("")

    lines += ["## Посекундная таблица", "",
              "Времена — суммарно по зонам, начавшимся в эту секунду, по всем потокам. Вложенные зоны перекрываются.", "",
              "| " + " | ".join(cols) + " |", "|" + "---:|" * len(cols)]
    for r in rows:
        lines.append("| " + " | ".join(str(r[c]) for c in cols) + " |")
    lines += ["", "## Легенда зон", ""]
    for col, zone in {**MAIN_ZONES, **WORKER_ZONES}.items():
        lines.append(f"- `{col}` — `{zone}`")
    md_path = out_dir / f"{stem}_summary.md"
    md_path.write_text("\n".join(lines) + "\n", encoding="utf-8")

    print(f"Готово:\n  {csv_path}\n  {md_path}")


if __name__ == "__main__":
    main()
