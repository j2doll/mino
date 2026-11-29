import argparse
import re
import sys
from pathlib import Path
from typing import List, Optional

WIN_FRAME_RE = re.compile(
    r"^#(?P<index>\d+)\s+(?P<addr>0x[0-9a-fA-F]+)\s+in\s+(?P<func>.+?)(?:\s+at\s+(?P<file>.+?):(?P<line>\d+))?$"
)
LINUX_FRAME_RE = re.compile(
    r"^#(?P<index>\d+)\s+(?P<module>\S+)\s+\[(?P<addr>0x[0-9a-fA-F]+)\](?:\s+at\s+(?P<func>.+?)\s+(?P<file>/\S+?):(?P<line>\d+)(?:\s+\(.*\))?)?$"
)
REASON_ADDR_RE = re.compile(r"at\s+(0x[0-9a-fA-F]+|\(nil\))", re.IGNORECASE)
HANDLER_OR_SYSTEM_FUNCS = (
    "KiUserExceptionDispatcher",
    "RtlUserExceptionDispatcher",
    "posix_signal_handler",
    "cxx_terminate_handler",
    "handle_crash",
    "get_stack_trace",
)
SYSTEM_MARKERS = (
    "\\windows\\",
    "/usr/",
    "/lib/",
    "/lib64/",
    "\\vctools\\crt\\",
    "\\vcstartup\\",
)


def parse_frames(report_text: str) -> List[dict]:
    frames = []
    for line in report_text.splitlines():
        s = line.strip()
        m_win = WIN_FRAME_RE.match(s)
        if m_win:
            frames.append(
                {
                    "index": int(m_win.group("index")),
                    "addr": m_win.group("addr"),
                    "func": m_win.group("func").strip(),
                    "file": m_win.group("file").strip() if m_win.group("file") else None,
                    "line": int(m_win.group("line")) if m_win.group("line") else None,
                    "raw": s,
                }
            )
            continue

        m_lin = LINUX_FRAME_RE.match(s)
        if m_lin:
            frames.append(
                {
                    "index": int(m_lin.group("index")),
                    "addr": m_lin.group("addr"),
                    "func": m_lin.group("func").strip()
                    if m_lin.group("func")
                    else m_lin.group("module").strip(),
                    "file": m_lin.group("file").strip() if m_lin.group("file") else None,
                    "line": int(m_lin.group("line")) if m_lin.group("line") else None,
                    "raw": s,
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


def is_handler_or_system_frame(frame: dict) -> bool:
    func = frame.get("func") or ""
    file_path = (frame.get("file") or "").replace("\\", "/").lower()
    raw = (frame.get("raw") or "").replace("\\", "/").lower()

    if any(h in func for h in HANDLER_OR_SYSTEM_FUNCS):
        return True
    if any(marker.replace("\\", "/").lower() in file_path for marker in SYSTEM_MARKERS):
        return True
    if any(marker.replace("\\", "/").lower() in raw for marker in SYSTEM_MARKERS):
        return True
    return False


def find_crash_candidates(frames: List[dict], project_root: str) -> List[dict]:
    if not frames:
        return []

    root_lower = project_root.replace("/", "\\").lower() if project_root else ""

    # Priority 1: Non-handler/non-system frames matching the project root keyword
    if root_lower:
        proj_frames = [
            f
            for f in frames
            if not is_handler_or_system_frame(f)
            and f["file"]
            and root_lower in f["file"].replace("/", "\\").lower()
        ]
        if proj_frames:
            return proj_frames

    # Priority 2: Any non-handler/non-system frame with a source file
    user_frames = [f for f in frames if not is_handler_or_system_frame(f) and f["file"]]
    if user_frames:
        return user_frames

    # Priority 3: Any frame not in handler/system list
    non_sys = [f for f in frames if not is_handler_or_system_frame(f)]
    return non_sys if non_sys else frames[:1]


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
