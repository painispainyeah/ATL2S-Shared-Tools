#!/usr/bin/env python3
"""Build, launch, monitor and stop the native Windows A-Shell desktop runner."""
from __future__ import annotations

import os
import queue
import shutil
import subprocess
import threading
import tkinter as tk
from pathlib import Path
from tkinter import messagebox, ttk

HERE = Path(__file__).resolve().parent
SOURCE = HERE / "ashell.cpp"
BACKEND = HERE / "platform_win32.cpp"
OUTPUT = HERE / "ashell-windows.exe"

# Prefer the cross-compiler when running inside Linux/WSL. A plain Linux g++
# cannot compile the Win32 backend, even though it is also called "g++".
COMPILER_CANDIDATES = (
    "x86_64-w64-mingw32-g++",
    "x86_64-w64-mingw32-g++-posix",
    "x86_64-w64-mingw32-g++-win32",
    "g++",
)


def find_mingw_compiler() -> tuple[str | None, str]:
    """Return a compiler whose target is MinGW, plus a useful diagnostic."""
    found: list[str] = []
    for name in COMPILER_CANDIDATES:
        compiler = shutil.which(name)
        if not compiler or compiler in found:
            continue
        found.append(compiler)
        try:
            result = subprocess.run(
                [compiler, "-dumpmachine"],
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
                errors="replace",
                timeout=8,
                check=False,
            )
        except (OSError, subprocess.TimeoutExpired):
            continue
        target = result.stdout.strip()
        if result.returncode == 0 and "mingw" in target.lower():
            return compiler, target

    if not found:
        return None, (
            "No MinGW compiler was found on PATH. In Ubuntu/WSL install it with:\n\n"
            "sudo apt update\n"
            "sudo apt install mingw-w64\n\n"
            "Then verify with:\n"
            "x86_64-w64-mingw32-g++ -dumpmachine\n\n"
            "Close and reopen the runner after installation."
        )

    return None, (
        "A C++ compiler was found, but none targets Windows (MinGW).\n"
        "A normal Linux g++ is not enough for platform_win32.cpp.\n\n"
        "In Ubuntu/WSL install the cross-compiler with:\n"
        "sudo apt update\n"
        "sudo apt install mingw-w64\n\n"
        "Then verify with:\n"
        "x86_64-w64-mingw32-g++ -dumpmachine\n\n"
        "Detected compiler(s):\n" + "\n".join(found)
    )


class RunnerTool:
    def __init__(self, root: tk.Tk) -> None:
        self.root = root
        self.root.title("A-Shell Runner")
        self.root.geometry("820x560")
        self.root.minsize(650, 420)

        self.events: queue.Queue[tuple] = queue.Queue()
        self.process: subprocess.Popen[str] | None = None
        self.busy = False
        self.closing = False

        self._build_ui()
        self._set_status("Stopped", "#777777")
        self.root.after(100, self._drain_events)
        self.root.protocol("WM_DELETE_WINDOW", self._close)

        self._log("A-Shell Windows Runner")
        self._log(f"Source: {SOURCE}")
        self._log("Builds and launches the shared ashell.cpp with the Win32 platform backend.")
        self._log("Compiler detection checks for a Windows-targeting MinGW compiler, including WSL cross-compilers.")
        self._log("")

    def _build_ui(self) -> None:
        style = ttk.Style()
        try:
            style.theme_use("vista")
        except tk.TclError:
            pass

        outer = ttk.Frame(self.root, padding=12)
        outer.pack(fill="both", expand=True)

        header = ttk.Frame(outer)
        header.pack(fill="x")
        ttk.Label(header, text="A-Shell Runner", font=("Segoe UI", 17, "bold")).pack(side="left")
        self.status = ttk.Label(header, text="Stopped", font=("Segoe UI", 10, "bold"))
        self.status.pack(side="right")

        ttk.Label(
            outer,
            text="Run the real A-Shell desktop on Windows without booting ATL2S or QEMU.",
        ).pack(anchor="w", pady=(3, 12))

        controls = ttk.Frame(outer)
        controls.pack(fill="x", pady=(0, 10))

        self.run_button = ttk.Button(controls, text="▶  Run", command=self.run)
        self.run_button.pack(side="left")
        self.stop_button = ttk.Button(controls, text="■  Stop", command=self.stop, state="disabled")
        self.stop_button.pack(side="left", padx=(6, 0))
        self.restart_button = ttk.Button(controls, text="↻  Restart", command=self.restart)
        self.restart_button.pack(side="left", padx=(6, 0))
        self.build_button = ttk.Button(controls, text="Build only", command=self.build_only)
        self.build_button.pack(side="left", padx=(6, 0))
        ttk.Button(controls, text="Clear log", command=self.clear_log).pack(side="right")

        ttk.Separator(outer).pack(fill="x", pady=(0, 10))

        log_header = ttk.Frame(outer)
        log_header.pack(fill="x")
        ttk.Label(log_header, text="Build and runtime output", font=("Segoe UI", 10, "bold")).pack(side="left")
        ttk.Label(log_header, text="The desktop opens in its own window").pack(side="right")

        log_frame = ttk.Frame(outer)
        log_frame.pack(fill="both", expand=True, pady=(6, 0))
        self.log = tk.Text(
            log_frame,
            wrap="word",
            height=16,
            bg="#111820",
            fg="#d7e1ea",
            insertbackground="#ffffff",
            relief="flat",
            font=("Consolas", 9),
            padx=10,
            pady=8,
            state="disabled",
        )
        scrollbar = ttk.Scrollbar(log_frame, orient="vertical", command=self.log.yview)
        self.log.configure(yscrollcommand=scrollbar.set)
        self.log.pack(side="left", fill="both", expand=True)
        scrollbar.pack(side="right", fill="y")

        footer = ttk.Frame(outer)
        footer.pack(fill="x", pady=(9, 0))
        ttk.Label(footer, text=f"Project: {HERE}").pack(side="left")
        ttk.Label(footer, text="A2FS files: runner-data\\").pack(side="right")

    def _set_status(self, value: str, color: str) -> None:
        self.status.configure(text=value, foreground=color)

    def _log(self, line: str) -> None:
        self.log.configure(state="normal")
        self.log.insert("end", line.rstrip("\n") + "\n")
        self.log.see("end")
        self.log.configure(state="disabled")

    def clear_log(self) -> None:
        self.log.configure(state="normal")
        self.log.delete("1.0", "end")
        self.log.configure(state="disabled")

    def _set_busy(self, busy: bool) -> None:
        self.busy = busy
        state = "disabled" if busy else "normal"
        self.run_button.configure(state=state)
        self.restart_button.configure(state=state)
        self.build_button.configure(state=state)
        self.stop_button.configure(state="normal" if self.process else "disabled")

    def _compile_worker(self, launch_after: bool) -> None:
        compiler, target = find_mingw_compiler()
        if not compiler:
            self.events.put(("build-failed", target))
            return

        command = [
            compiler,
            "-std=c++17",
            "-O2",
            "-Wall",
            "-Wextra",
            "-Wpedantic",
            "-D_WIN32_WINNT=0x0601",
            "-static",
            "-static-libgcc",
            "-static-libstdc++",
            str(SOURCE),
            str(BACKEND),
            "-lgdi32",
            "-luser32",
            "-o",
            str(OUTPUT),
        ]
        self.events.put(("log", f"Compiler: {compiler}"))
        self.events.put(("log", f"Target: {target}"))
        self.events.put(("log", "Building A-Shell Windows Runner..."))
        self.events.put(("log", " ".join(f'"{part}"' if " " in part else part for part in command)))

        try:
            result = subprocess.run(
                command,
                cwd=HERE,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
                errors="replace",
                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
                check=False,
            )
        except OSError as exc:
            self.events.put(("build-failed", str(exc)))
            return

        if result.stdout:
            for line in result.stdout.splitlines():
                self.events.put(("log", line))
        if result.returncode != 0:
            self.events.put(("build-failed", f"Compiler exited with code {result.returncode}."))
            return
        self.events.put(("build-ok", launch_after))

    def _begin_build(self, launch_after: bool) -> None:
        if self.busy:
            return
        if not SOURCE.is_file() or not BACKEND.is_file():
            message = "The runner source files are missing. Keep runner_tool.py beside ashell.cpp and platform_win32.cpp."
            self._log(message)
            messagebox.showerror("A-Shell Runner", message)
            return
        self._set_busy(True)
        self._set_status("Building...", "#b7791f")
        threading.Thread(target=self._compile_worker, args=(launch_after,), daemon=True).start()

    def build_only(self) -> None:
        if self.process and self.process.poll() is None:
            messagebox.showinfo("A-Shell Runner", "Stop the running desktop before rebuilding it.")
            return
        self._begin_build(False)

    def run(self) -> None:
        if self.process and self.process.poll() is None:
            self._log("The desktop is already running.")
            return
        self._begin_build(True)

    def restart(self) -> None:
        self.stop()
        self._begin_build(True)

    def _launch(self) -> None:
        if not OUTPUT.is_file():
            self._log("Runner executable was not created.")
            self._set_status("Build failed", "#c53030")
            return
        try:
            self.process = subprocess.Popen(
                [str(OUTPUT)],
                cwd=HERE,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
                errors="replace",
                bufsize=1,
                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
            )
        except OSError as exc:
            self._log(f"Could not launch runner: {exc}")
            self.process = None
            self._set_status("Launch failed", "#c53030")
            return

        self._set_status("Running", "#238636")
        self.stop_button.configure(state="normal")
        self._log("A-Shell desktop started.")
        threading.Thread(target=self._read_process_output, args=(self.process,), daemon=True).start()

    def _read_process_output(self, process: subprocess.Popen[str]) -> None:
        assert process.stdout is not None
        for line in process.stdout:
            self.events.put(("log", line.rstrip("\n")))
        code = process.wait()
        self.events.put(("process-exited", process, code))

    def stop(self) -> None:
        process = self.process
        if process and process.poll() is None:
            self._log("Stopping A-Shell...")
            process.terminate()
            try:
                process.wait(timeout=3)
            except subprocess.TimeoutExpired:
                process.kill()
        self.process = None
        self.stop_button.configure(state="disabled")
        if not self.busy:
            self._set_status("Stopped", "#777777")

    def _drain_events(self) -> None:
        try:
            while True:
                event = self.events.get_nowait()
                kind = event[0]
                if kind == "log":
                    self._log(event[1])
                elif kind == "build-failed":
                    self._log(event[1])
                    self._set_status("Build failed", "#c53030")
                    self._set_busy(False)
                    messagebox.showerror("A-Shell build failed", event[1])
                elif kind == "build-ok":
                    launch_after = event[1]
                    self._log("Build successful.")
                    self._set_busy(False)
                    if launch_after:
                        self._launch()
                    else:
                        self._set_status("Built", "#238636")
                elif kind == "process-exited":
                    process, code = event[1], event[2]
                    if self.process is process:
                        self.process = None
                        self.stop_button.configure(state="disabled")
                        if not self.closing:
                            self._set_status("Stopped" if code == 0 else f"Exited ({code})",
                                             "#777777" if code == 0 else "#c53030")
                            self._log(f"Runner process exited with code {code}.")
        except queue.Empty:
            pass

        if not self.closing:
            self.root.after(100, self._drain_events)

    def _close(self) -> None:
        self.closing = True
        process = self.process
        if process and process.poll() is None:
            process.terminate()
        self.root.destroy()


def main() -> None:
    root = tk.Tk()
    RunnerTool(root)
    root.mainloop()


if __name__ == "__main__":
    main()
