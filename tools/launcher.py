"""Desktop launcher for a self-contained Nabbit package."""

import ctypes
from datetime import datetime
import os
from pathlib import Path
import queue
import sys
import threading
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

# The native bootstrap uses isolated Python, so only add our packaged tools
sys.path.insert(0, str(Path(__file__).resolve().parent))

from nabbit_tools import i18n
from nabbit_tools.bundle import APP_ICON, Bundle
from nabbit_tools.icon import icon_png
from nabbit_tools.i18n import event_label, tr
from nabbit_tools.launcher import (
    PrepareJob,
    Settings,
    installed_release,
    launcher_lock,
    open_path,
    start_game,
    user_directory,
)
from nabbit_tools.profiles import Profiles
from nabbit_tools.profile_ui import ProfileDialog
from nabbit_tools.releases import rollback_release
from nabbit_tools.process import Cancelled
from nabbit_tools.diagnostics import export_diagnostics


LANGUAGES = (
    ("auto", None),
    ("zh-Hans", "简体中文"),
    ("zh-Hant", "繁體中文"),
    ("en-US", "English (US)"),
    ("en-GB", "English (UK)"),
    ("ja", "日本語"),
    ("fr", "Français"),
    ("fr-CA", "Français (Canada)"),
    ("de", "Deutsch"),
    ("it", "Italiano"),
    ("es", "Español"),
    ("es-419", "Español (Latinoamérica)"),
    ("nl", "Nederlands"),
    ("pt", "Português"),
    ("ru", "Русский"),
    ("ko", "한국어"),
)


class Launcher:
    def __init__(self, root, bundle):
        self.root, self.bundle = root, bundle
        self.settings = Settings(bundle)
        self.profiles = Profiles(self.settings)
        self.profile_dialog = None
        self.events = queue.Queue(maxsize=256)
        self.job = None
        self.operation_cancel = None
        self.busy = False
        self.closing = False
        self.game = None
        self.log_path = None
        self.editable = []
        root.tk.call("package", "require", "msgcat")
        root.tk.call("::msgcat::mclocale", "zh_cn" if i18n.LANGUAGE == "zh" else "en")
        root.title(tr("title"))
        icon = bundle.verify_file(APP_ICON)
        if os.name == "nt":
            # Create the window class first so Tk assigns both icon sizes
            root.update_idletasks()
            root.iconbitmap(default=str(icon))
        else:
            root.iconphoto(True, tk.PhotoImage(master=root, data=icon_png(icon)))
        root.minsize(820, 620)
        root.geometry("920x700")
        root.protocol("WM_DELETE_WINDOW", self.close)
        style = ttk.Style(root)
        if "vista" in style.theme_names():
            style.theme_use("vista")
        if os.name == "nt" and i18n.LANGUAGE == "zh":
            root.option_add("*Font", "{Microsoft YaHei UI} 10")
        body = ttk.Frame(root, padding=20)
        body.pack(fill="both", expand=True)
        header = ttk.Frame(body)
        header.pack(fill="x")
        ttk.Label(
            header, text="Nabbit", font=("Segoe UI" if os.name == "nt" else "sans", 22, "bold")
        ).pack(anchor="w")
        ttk.Label(header, text=tr("welcome")).pack(anchor="w", pady=(2, 14))
        self.values = {}
        self.input_rows = {}
        self.compact = False
        inputs = ttk.LabelFrame(body, text=tr("input_locations"), padding=12)
        inputs.pack(fill="x")
        inputs.columnconfigure(1, weight=1)
        self.mode = tk.StringVar(value=self.settings.get("launcher.mode", "package"))
        if self.mode.get() not in {"package", "game"}:
            self.mode.set("package")
        radios = ttk.Frame(inputs)
        radios.grid(row=0, column=0, columnspan=3, sticky="w", pady=(0, 8))
        for label, value in ((tr("package_mode"), "package"), (tr("imported_mode"), "game")):
            radio = ttk.Radiobutton(
                radios, text=label, value=value, variable=self.mode, command=self.update_mode
            )
            radio.pack(side="left", padx=(0, 18))
            self.editable.append(radio)
        for row, (key, label, directory) in enumerate(
            (
                ("source", tr("base_game"), False),
                ("update", tr("update"), False),
                ("keys", "prod.keys", False),
                ("firmware", tr("firmware"), False),
                ("game", tr("imported_game"), True),
                ("install", tr("installation"), True),
            ),
            1,
        ):
            value = self.settings.get(
                "launcher." + key,
                str(user_directory() / "installation") if key == "install" else "",
            )
            self.values[key] = tk.StringVar(value=value)
            ttk.Label(inputs, text=label).grid(row=row, column=0, sticky="w", padx=(0, 10), pady=3)
            entry = ttk.Entry(inputs, textvariable=self.values[key])
            entry.grid(row=row, column=1, sticky="ew", padx=(0, 8), pady=3)
            if key == "firmware":
                buttons = ttk.Frame(inputs)
                buttons.grid(row=row, column=2, pady=3)
                archive = ttk.Button(
                    buttons, text="ZIP…", command=lambda: self.browse("firmware", False)
                )
                archive.pack(side="left")
                folder = ttk.Button(
                    buttons, text=tr("folder"), command=lambda: self.browse("firmware", True)
                )
                folder.pack(side="left", padx=(4, 0))
                widgets = (entry, archive, folder)
            else:
                button = ttk.Button(
                    inputs,
                    text=tr("browse"),
                    command=lambda key=key, directory=directory: self.browse(key, directory),
                )
                button.grid(row=row, column=2, pady=3)
                widgets = (entry, button)
            self.editable.extend(widgets)
            self.values[key + "_widgets"] = widgets
            self.input_rows[key] = inputs.grid_slaves(row=row)
        ttk.Label(inputs, text=tr("firmware_hint"), wraplength=740).grid(
            row=7, column=0, columnspan=3, sticky="w", pady=(6, 0)
        )
        self.values["firmware"].trace_add("write", lambda *args: self.update_mode())
        options = ttk.Frame(body)
        options.pack(fill="x", pady=12)
        ttk.Label(options, text=tr("game_language")).pack(side="left")
        selected = self.settings.get("game.language", "auto")
        self.language = ttk.Combobox(
            options,
            state="readonly",
            width=24,
            values=[label or tr("system_default") for _, label in LANGUAGES],
        )
        self.language.current(
            next((i for i, (code, _) in enumerate(LANGUAGES) if code == selected), 0)
        )
        self.language.pack(side="left", padx=8)
        self.language.bind("<<ComboboxSelected>>", self.save_language)
        ttk.Label(options, text=tr("next_launch")).pack(side="left")
        profiles = ttk.Frame(body)
        profiles.pack(fill="x", pady=(0, 12))
        self.profile_name = tk.StringVar()
        ttk.Label(profiles, textvariable=self.profile_name).pack(side="left")
        self.profile_button = ttk.Button(
            profiles, text=tr("manage_profiles"), command=self.manage_profiles
        )
        self.profile_button.pack(side="right")
        self.refresh_profile()
        controls = ttk.Frame(body)
        controls.pack(fill="x", pady=(0, 12))
        self.prepare_button = ttk.Button(controls, text=tr("prepare"), command=self.prepare)
        self.prepare_button.pack(side="left")
        self.cancel_button = ttk.Button(
            controls, text=tr("cancel_preparation"), command=self.cancel, state="disabled"
        )
        self.cancel_button.pack(side="left", padx=8)
        self.play_button = ttk.Button(controls, text=tr("play"), command=self.play)
        self.play_button.pack(side="left")
        ttk.Button(
            controls,
            text=tr("saves_folder"),
            command=lambda: self.open_directory(user_directory() / "save"),
        ).pack(side="right")
        ttk.Button(
            controls,
            text=tr("run_logs"),
            command=lambda: self.open_directory(user_directory() / "logs"),
        ).pack(side="right", padx=8)
        ttk.Button(controls, text=tr("task_logs"), command=self.open_task_log).pack(side="right")
        versions = ttk.Frame(body)
        versions.pack(fill="x", pady=(0, 12))
        self.rollback_button = ttk.Button(versions, text=tr("rollback"), command=self.rollback)
        self.rollback_button.pack(side="left")
        ttk.Label(versions, text=tr("rollback_hint"), wraplength=320).pack(side="left", padx=12)
        self.diagnostic_button = ttk.Button(
            versions, text=tr("diagnostics"), command=self.diagnostics
        )
        self.diagnostic_button.pack(side="right")
        self.status = tk.StringVar(value=tr("select_inputs"))
        ttk.Label(body, textvariable=self.status, wraplength=760).pack(anchor="w")
        self.progress = ttk.Progressbar(body, mode="determinate", maximum=100)
        self.progress.pack(fill="x", pady=(8, 12))
        self.detail = tk.Text(
            body,
            height=9,
            wrap="word",
            state="disabled",
            font=("Consolas", 9) if os.name == "nt" else "TkFixedFont",
        )
        self.detail.pack(fill="both", expand=True)
        self.install_timer = None
        self.values["install"].trace_add("write", self.install_changed)
        self.update_mode()
        self.refresh_install()
        root.update_idletasks()
        width = min(max(920, root.winfo_reqwidth()), root.winfo_screenwidth() - 80)
        height = min(max(700, root.winfo_reqheight()), root.winfo_screenheight() - 80)
        # Pack allocates space in order. Switch to the compact layout when
        # the header and normal padding would leave fewer than three lines.
        threshold = body.winfo_reqheight() - self.detail.winfo_reqheight() * 2 // 3

        def resize(event):
            compact = event.height < threshold
            if compact == self.compact:
                return
            self.compact = compact
            if compact:
                header.pack_forget()
            else:
                header.pack(before=inputs, fill="x")
            body.configure(padding=8 if compact else 20)
            inputs.configure(padding=6 if compact else 12)
            self.update_mode()
            gap = 4 if compact else 12
            options.pack_configure(pady=gap)
            for row in (profiles, controls, versions):
                row.pack_configure(pady=(0, gap))
            self.progress.pack_configure(pady=(4, 4) if compact else (8, 12))

        body.bind("<Configure>", resize)
        root.geometry(f"{width}x{height}")
        root.after(80, self.drain)

    def browse(self, key, directory):
        if directory:
            path = filedialog.askdirectory(
                parent=self.root, title=tr("choose_folder"), mustexist=key != "install"
            )
        else:
            types = [(tr("game_files"), "*.nsp *.xci"), (tr("all_files"), "*")]
            if key == "keys":
                types = [(tr("key_files"), "*.keys"), (tr("all_files"), "*")]
            elif key == "firmware":
                types = [(tr("firmware_zip"), "*.zip"), (tr("all_files"), "*")]
            path = filedialog.askopenfilename(
                parent=self.root, title=tr("open_file"), filetypes=types
            )
        if path:
            self.values[key].set(path)
            if key == "install":
                self.refresh_install()

    def update_mode(self):
        imported = self.mode.get() == "game"
        for key, row in self.input_rows.items():
            visible = key in {"install", "firmware", "keys"} or (key == "game") == imported
            for widget in row:
                if visible:
                    widget.grid(pady=1 if self.compact else 3)
                else:
                    widget.grid_remove()
            enabled = (
                visible
                and not self.busy
                and (key != "keys" or not imported or bool(self.values["firmware"].get().strip()))
            )
            for widget in self.values[key + "_widgets"]:
                widget.configure(state="normal" if enabled else "disabled")

    def workspace(self):
        value = self.values["install"].get().strip()
        if not value or not Path(value).is_absolute():
            raise ValueError(tr("absolute_install"))
        return Path(value).resolve()

    def install_changed(self, *_):
        # Invalidate the old selection immediately, but avoid inspecting
        # every intermediate directory while the user types a new path.
        self.play_button.configure(state="disabled")
        self.rollback_button.configure(state="disabled")
        self.status.set(tr("checking_install"))
        if self.install_timer is not None:
            self.root.after_cancel(self.install_timer)
        self.install_timer = self.root.after(200, self.refresh_install)

    def refresh_install(self):
        if self.install_timer is not None:
            self.root.after_cancel(self.install_timer)
            self.install_timer = None
            self.status.set(tr("select_install"))
        ready = False
        rollback = False
        try:
            workspace = self.workspace()
            rollback = (workspace / "previous-build.json").is_file()
            installed_release(workspace)
            ready = True
            self.status.set(tr("ready"))
        except (OSError, ValueError, RuntimeError):
            pass
        if self.game is not None and self.game.poll() is None:
            ready = False
            rollback = False
        self.play_button.configure(state="normal" if ready and not self.busy else "disabled")
        self.rollback_button.configure(state="normal" if rollback and not self.busy else "disabled")

    def save_language(self, event=None):
        try:
            index = self.language.current()
            if index >= 0:
                self.settings.set("game.language", LANGUAGES[index][0])
        except Exception as error:
            self.error(error)

    def set_busy(self, busy):
        self.busy = busy
        self.profile_button.configure(state="disabled" if busy else "normal")
        self.diagnostic_button.configure(state="disabled" if busy else "normal")
        self.prepare_button.configure(state="disabled" if busy else "normal")
        self.cancel_button.configure(
            state="normal" if busy and (self.job or self.operation_cancel) else "disabled"
        )
        self.cancel_button.configure(
            text=tr("cancel_operation") if self.operation_cancel else tr("cancel_preparation")
        )
        for widget in self.editable:
            widget.configure(state="disabled" if busy else "normal")
        self.update_mode()
        self.refresh_install()

    def refresh_profile(self):
        data = self.profiles.read()
        entry = next(entry for entry in data["profiles"] if entry["id"] == data["active"])
        self.profile_name.set(tr("next_profile", name=entry["name"]))

    def manage_profiles(self):
        try:
            if self.profile_dialog:
                self.profile_dialog.root.lift()
            else:
                self.profile_dialog = ProfileDialog(self, user_directory())
        except Exception as error:
            self.error(error)

    def maintenance(self, action, finished, *, operation="save_action", cancel=None):
        self.operation_cancel = cancel
        self.set_busy(True)
        self.status.set(tr("working", operation=tr(operation)))

        def worker():
            result, error = None, None
            try:
                result = action()
            except Exception as caught:
                error = caught
            self.events.put(
                {
                    "type": "maintenance",
                    "result": result,
                    "error": error,
                    "finished": finished,
                    "operation": operation,
                }
            )

        threading.Thread(target=worker, daemon=True).start()

    def rollback(self):
        try:
            workspace = self.workspace()
            cancel = threading.Event()

            def finished(result, error):
                if error is None:
                    self.status.set(tr("rolled_back"))

            self.maintenance(
                lambda: rollback_release(workspace, self.events.put, cancel.is_set),
                finished,
                operation="rollback_action",
                cancel=cancel,
            )
        except Exception as error:
            self.error(error)

    def diagnostics(self):
        try:
            destination = filedialog.asksaveasfilename(
                parent=self.root,
                title=tr("diagnostics_title"),
                initialfile="nabbit-diagnostics-"
                + datetime.now().strftime("%Y%m%d-%H%M%S")
                + ".zip",
                defaultextension=".zip",
                filetypes=[(tr("diagnostics_zip"), "*.zip")],
            )
            if not destination:
                return
            workspace, user = self.workspace(), user_directory()
            version = getattr(self.bundle, "manifest", {}).get("version", "unknown")

            def finished(result, error):
                if error is None:
                    self.status.set(tr("diagnostics_saved", path=result))

            self.maintenance(
                lambda: export_diagnostics(destination, user, workspace, version),
                finished,
                operation="diagnostics_action",
            )
        except Exception as error:
            self.error(error)

    def prepare(self):
        try:
            workspace = self.workspace()
            options = {
                key: self.values[key].get().strip()
                for key in ("game", "source", "update", "keys", "firmware")
            }
            if self.mode.get() == "game":
                request = self.bundle.request(
                    game=options["game"],
                    firmware=options["firmware"],
                    keys=options["keys"] if options["firmware"] else None,
                )
            else:
                request = self.bundle.request(
                    source=options["source"],
                    update=options["update"],
                    keys=options["keys"],
                    firmware=options["firmware"],
                )
            self.settings.set("launcher.mode", self.mode.get())
            for key in ("game", "source", "update", "keys", "firmware", "install"):
                self.settings.set("launcher." + key, self.values[key].get().strip())
            self.job = PrepareJob(self.bundle, workspace, request, self.events.put)
            self.set_busy(True)
            self.status.set(tr("checking_setup"))
            self.progress["value"] = 0
            threading.Thread(target=self.job.run, daemon=True).start()
        except Exception as error:
            self.error(error)

    def cancel(self):
        if self.job:
            self.job.cancel()
            self.cancel_button.configure(state="disabled")
            self.status.set(tr("cancelling_preparation"))
        elif self.operation_cancel:
            self.operation_cancel.set()
            self.cancel_button.configure(state="disabled")
            self.status.set(tr("cancelling_operation"))

    def play(self):
        try:
            workspace = self.workspace()
        except Exception as error:
            self.error(error)
            return
        self.set_busy(True)
        self.status.set(tr("starting"))

        def worker():
            try:
                game = start_game(workspace)
            except Exception as error:
                self.events.put({"type": "finished", "status": "failed", "message": str(error)})
                return
            # A pre-existing installation may never have been prepared by
            # this user. Remember it only after verification and startup.
            try:
                if self.settings.get("launcher.install") != str(workspace):
                    self.settings.set("launcher.install", str(workspace))
            except (OSError, ValueError) as error:
                self.events.put({"type": "error", "message": tr("install_save_error", error=error)})
            self.events.put({"type": "started", "game": game})

        threading.Thread(target=worker, daemon=True).start()

    def append(self, text):
        self.detail.configure(state="normal")
        self.detail.insert("end", text[-16384:])
        lines = int(self.detail.index("end-1c").split(".")[0])
        if lines > 500:
            self.detail.delete("1.0", f"{lines - 400}.0")
        self.detail.see("end")
        self.detail.configure(state="disabled")

    def drain(self):
        for _ in range(100):
            try:
                event = self.events.get_nowait()
            except queue.Empty:
                break
            kind = event.get("type")
            if kind == "stage":
                stage = event_label("stage", event.get("stage", tr("preparation")))
                status = event_label("status", event.get("status", ""))
                message = tr("stage_status", stage=stage, status=status)
                self.status.set(message)
                self.append(message + "\n")
                self.progress["value"] = 0 if event.get("status") == "running" else 100
            elif kind == "progress":
                total, completed = event.get("total", 0), event.get("completed", 0)
                if total:
                    self.progress["value"] = min(100, completed * 100 / total)
                    stage = event_label("stage", event.get("operation", tr("preparation")))
                    self.status.set(
                        tr("stage_progress", stage=stage, completed=completed, total=total)
                    )
            elif kind == "output":
                self.append(event.get("text", ""))
            elif kind == "log":
                self.log_path = Path(event["path"])
            elif kind == "error":
                self.append(event.get("message", tr("preparation_failed")) + "\n")
            elif kind == "started":
                self.game = event["game"]
                self.set_busy(False)
                self.status.set(tr("started"))
            elif kind == "maintenance":
                self.operation_cancel = None
                self.set_busy(False)
                operation = tr(event.get("operation", "operation"))
                cancelled = isinstance(event["error"], Cancelled)
                result = (
                    "operation_cancelled"
                    if cancelled
                    else "operation_failed"
                    if event["error"]
                    else "operation_done"
                )
                self.status.set(tr(result, operation=operation))
                event["finished"](event["result"], event["error"])
                if event["error"] and not cancelled and not self.closing:
                    self.error(event["error"])
            elif kind == "finished":
                self.job = None
                self.set_busy(False)
                status = event.get("status")
                result = {"complete": "prepared", "cancelled": "cancelled"}.get(status, "failed")
                self.status.set(tr(result))
                if event.get("message"):
                    self.append(event["message"] + "\n")
                if status == "complete":
                    self.progress["value"] = 100
            if self.closing and not self.busy:
                self.root.destroy()
                return
        if self.game is not None and self.game.poll() is not None:
            code = self.game.returncode
            self.game = None
            self.refresh_install()
            if code:
                self.status.set(tr("exited", code=code))
        self.root.after(80, self.drain)

    def error(self, error):
        messagebox.showerror(tr("title"), str(error), parent=self.root)

    def open_directory(self, directory):
        try:
            directory.mkdir(parents=True, exist_ok=True)
            open_path(directory)
        except Exception as error:
            self.error(error)

    def open_task_log(self):
        try:
            if self.log_path and self.log_path.is_file():
                open_path(self.log_path)
            else:
                self.open_directory(self.workspace() / "logs")
        except Exception as error:
            self.error(error)

    def close(self):
        if self.busy:
            self.closing = True
            self.cancel()
        else:
            self.root.destroy()


def main():
    if os.name == "nt":
        ctypes.windll.user32.SetProcessDPIAware()
    root = tk.Tk(className="Nabbit")
    root.withdraw()
    try:
        with launcher_lock():
            bundle = Bundle(Path(__file__).resolve().parents[2])
            Launcher(root, bundle)
            root.deiconify()
            root.mainloop()
        return 0
    except Exception as error:
        messagebox.showerror(tr("title"), str(error), parent=root)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
