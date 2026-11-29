import argparse
import re
import sys
from pathlib import Path
from typing import List, Optional

FRAME_RE = re.compile(
    r"^#(?P<index>\d+)\s+(?P<addr>0x[0-9a-fA-F]+)\s+in\s+(?P<func>.+?)(?:\s+at\s+(?P<file>.+?):(?P<line>\d+))?$"
)
REASON_ADDR_RE = re.compile(r"at\s+(0x[0-9a-fA-F]+)", re.IGNORECASE)
DISPATCHERS = {"KiUserExceptionDispatcher", "RtlUserExceptionDispatcher"}
SYSTEM_MARKERS = (
    "\\windows\\",
    "/usr/",
    "/lib/",
    "\\vctools\\crt\\",
    "\\vcstartup\\",
)


def parse_frames(report_text: str) -> List[dict]:
    frames = []
    for line in report_text.splitlines():
        m = FRAME_RE.match(line.strip())
        if m:
            frames.append(
                {
                    "index": int(m.group("index")),
                    "addr": m.group("addr"),
                    "func": m.group("func").strip(),
                    "file": m.group("file").strip() if m.group("file") else None,
                    "line": int(m.group("line")) if m.group("line") else None,
                    "raw": line.strip(),
                }
            )
    return frames


def extract_exception_addr(report_text: str) -> Optional[str]:
    for line in report_text.splitlines():
        if line.strip().startswith("- Reason:"):
            m = REASON_ADDR_RE.search(line)
            if m:
                return m.group(1)
    return None


def is_user_frame(frame: dict, project_root: str) -> bool:
    file_path = frame.get("file") or ""
    if not file_path:
        return False
    norm_path = file_path.replace("/", "\\").lower()
    if project_root and project_root.replace("/", "\\").lower() in norm_path:
        return True
    return not any(marker in norm_path for marker in SYSTEM_MARKERS)


def find_crash_candidates(frames: List[dict], project_root: str) -> List[dict]:
    if not frames:
        return []

    dispatcher_idx = -1
    for i, f in enumerate(frames):
        if any(d in f["func"] for d in DISPATCHERS):
            dispatcher_idx = i

    search_pool = frames[dispatcher_idx + 1 :] if dispatcher_idx >= 0 else frames

    # Priority 1: Frames matching the project root keyword
    if project_root:
        root_lower = project_root.replace("/", "\\").lower()
        proj_frames = [
            f
            for f in search_pool
            if f["file"] and root_lower in f["file"].replace("/", "\\").lower()
        ]
        if proj_frames:
            return proj_frames

    # Priority 2: General user code frames after the exception dispatcher
    user_frames = [f for f in search_pool if is_user_frame(f, project_root)]
    if user_frames:
        return user_frames

    # Priority 3: First frame right after the dispatcher or the top frame
    return search_pool if search_pool else frames[:1]


def show_source_context(file_path: str, line_no: int, context: int = 2) -> None:
    p = Path(file_path)
    if not p.is_file():
        return
    try:
        lines = p.read_text(encoding="utf-8", errors="replace").splitlines()
    except OSError:
        return

    start = max(1, line_no - context)
    end = min(len(lines), line_no + context)
    print("  [Source Context]")
    for idx in range(start, end + 1):
        marker = ">>>" if idx == line_no else "   "
        print(f"    {marker} {idx:4d} | {lines[idx - 1]}")


def analyze_report(report_text: str, project_root: str = "mino") -> None:
    frames = parse_frames(report_text)
    exc_addr = extract_exception_addr(report_text)
    candidates = find_crash_candidates(frames, project_root)

    print("=== Crash Location Analysis ===")
    if exc_addr:
        print(f"- Exception Address (IP): {exc_addr}")

    if not candidates:
        print("- No call stack frames found.")
        return

    primary = candidates[0]
    print(f"- Most Likely Location: #{primary['index']} {primary['func']}")
    if primary["file"]:
        loc = f"{primary['file']}:{primary['line']}" if primary["line"] else primary["file"]
        print(f"- File/Line: {loc}")
        if primary["line"]:
            show_source_context(primary["file"], primary["line"])

    if len(candidates) > 1:
        print("- Additional Related Frames:")
        for c in candidates[1:]:
            loc = f" ({c['file']}:{c['line']})" if c["file"] and c["line"] else ""
            print(f"    * #{c['index']} {c['func']}{loc}")


def main() -> None:
    parser = argparse.ArgumentParser(
        description="Find the most likely crash location from a crash report."
    )
    parser.add_argument("-f", "--file", help="Path to the crash report text file")
    parser.add_argument("-t", "--text", help="Crash report string passed directly")
    parser.add_argument(
        "-p",
        "--project-root",
        default="mino",
        help="Project path keyword to prioritize (default: mino)",
    )
    args = parser.parse_args()

    if args.file:
        report_text = Path(args.file).read_text(encoding="utf-8", errors="replace")
    elif args.text:
        report_text = args.text
    elif not sys.stdin.isatty():
        report_text = sys.stdin.read()
    else:
        parser.print_help()
        sys.exit(1)

    analyze_report(report_text, project_root=args.project_root)


if __name__ == "__main__":
    main()
