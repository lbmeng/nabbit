"""Launcher profile and save management dialog."""

from pathlib import Path
import tkinter as tk
from tkinter import filedialog, messagebox, simpledialog, ttk

from .i18n import tr
from .profiles import DEFAULT_PROFILE
from .saves import Saves


class ProfileNameDialog(simpledialog.Dialog):
    def __init__(self, parent, initial):
        self.initial = initial
        super().__init__(parent, tr("profile_name"))

    def body(self, parent):
        ttk.Label(parent, text=tr("enter_name")).pack(anchor="w")
        self.entry = ttk.Entry(parent, width=32)
        self.entry.pack()
        self.entry.insert(0, self.initial)
        self.entry.selection_range(0, "end")
        return self.entry

    def buttonbox(self):
        buttons = ttk.Frame(self, padding=5)
        buttons.pack()
        ttk.Button(buttons, text=tr("ok"), command=self.ok, default="active").pack(
            side="left", padx=5
        )
        ttk.Button(buttons, text=tr("cancel"), command=self.cancel).pack(side="left", padx=5)
        self.bind("<Return>", self.ok)
        self.bind("<Escape>", self.cancel)

    def apply(self):
        self.result = self.entry.get()


class ProfileDialog:
    def __init__(self, launcher, user):
        self.launcher, self.user = launcher, Path(user)
        self.root = tk.Toplevel(launcher.root)
        self.root.title(tr("profiles_title"))
        self.root.transient(launcher.root)
        self.root.protocol("WM_DELETE_WINDOW", self.close)
        self.busy = False
        body = ttk.Frame(self.root, padding=18)
        body.pack(fill="both", expand=True)
        self.note = tk.StringVar()
        ttk.Label(body, textvariable=self.note, wraplength=560).grid(
            row=0, column=0, columnspan=3, sticky="w", pady=(0, 10)
        )
        self.choice = ttk.Combobox(body, state="readonly", width=54)
        self.choice.grid(row=1, column=0, columnspan=3, sticky="ew", pady=(0, 12))
        for column in range(3):
            body.columnconfigure(column, weight=1, uniform="actions")
        self.buttons = []
        actions = (
            (tr("create_profile"), self.create),
            (tr("rename_profile"), self.rename),
            (tr("select_profile"), self.select),
            (tr("export_save"), self.export),
            (tr("backup_save"), self.backup),
            (tr("restore_save"), self.recover),
            (tr("import_save"), self.import_zip),
            (tr("import_folder"), self.import_directory),
            (tr("clean_saves"), self.prune),
            (tr("open_saves"), self.open_save),
            (tr("open_backups"), self.open_backups),
            (tr("close"), self.close),
        )
        for index, (label, command) in enumerate(actions):
            button = ttk.Button(
                body, text=label, command=lambda command=command: self.invoke(command)
            )
            button.grid(row=index // 3 + 2, column=index % 3, sticky="ew", padx=3, pady=4)
            self.buttons.append(button)
        ttk.Label(body, text=tr("profile_help"), wraplength=560).grid(
            row=6, column=0, columnspan=3, sticky="w", pady=(12, 0)
        )
        self.refresh()

    def invoke(self, action):
        try:
            action()
        except Exception as error:
            self.launcher.error(error)

    def refresh(self, identity=None):
        data = self.launcher.profiles.read()
        self.entries = data["profiles"]
        self.choice["values"] = [
            tr("default_profile", name=entry["name"])
            if entry["id"] == DEFAULT_PROFILE
            else entry["name"]
            for entry in self.entries
        ]
        selected = next(
            (
                i
                for i, entry in enumerate(self.entries)
                if entry["id"] == (identity or data["active"])
            ),
            0,
        )
        self.choice.current(selected)
        name = next(entry["name"] for entry in self.entries if entry["id"] == data["active"])
        self.note.set(tr("profile_note", name=name))
        self.launcher.refresh_profile()

    def selected(self):
        index = self.choice.current()
        if not 0 <= index < len(self.entries):
            raise ValueError(tr("choose_profile"))
        return self.entries[index]

    def name(self, initial=""):
        name = ProfileNameDialog(self.root, initial).result
        if name is None:
            return None
        name = name.strip()
        if not name or len(name.encode("utf-8")) > 31:
            raise ValueError(tr("invalid_name"))
        return name

    def create(self):
        name = self.name()
        if name is not None:
            self.launcher.profiles.create(name)
            self.refresh()

    def rename(self):
        entry = self.selected()
        name = self.name(entry["name"])
        if name is not None:
            self.launcher.profiles.rename(entry["id"], name)
            self.refresh(entry["id"])

    def select(self):
        self.launcher.profiles.select(self.selected()["id"])
        self.refresh()

    def store(self):
        return Saves(self.user, self.selected()["id"])

    def run(self, action, describe):
        self.busy = True
        self.choice.configure(state="disabled")
        for button in self.buttons:
            button.configure(state="disabled")
        self.note.set(tr("saving"))

        def finished(result, error):
            self.busy = False
            self.choice.configure(state="readonly")
            for button in self.buttons:
                button.configure(state="normal")
            self.note.set(tr("save_error") if error else describe(result))

        self.launcher.maintenance(action, finished)

    def export(self):
        destination = filedialog.asksaveasfilename(
            parent=self.root,
            title=tr("export_title"),
            defaultextension=".zip",
            initialfile="nabbit-save.zip",
            filetypes=[(tr("save_zip"), "*.zip")],
        )
        if destination:
            store = self.store()
            self.run(lambda: store.export(destination), lambda result: tr("exported", path=result))

    def backup(self):
        store = self.store()
        self.run(store.backup, lambda result: tr("backed_up", path=result))

    def restore(self, source):
        if not source:
            return
        entry = self.selected()
        if not messagebox.askyesno(
            tr("import_title"), tr("import_confirm", name=entry["name"]), parent=self.root
        ):
            return
        store = self.store()
        self.run(
            lambda: store.restore(source),
            lambda result: (
                tr("imported_backup", path=result["backup"]) if result["backup"] else tr("imported")
            ),
        )

    def import_zip(self):
        self.restore(
            filedialog.askopenfilename(
                parent=self.root, title=tr("import_title"), filetypes=[(tr("nabbit_zip"), "*.zip")]
            )
        )

    def recover(self):
        directory = self.store().backups
        directory.mkdir(parents=True, exist_ok=True)
        self.restore(
            filedialog.askopenfilename(
                parent=self.root,
                title=tr("restore_title"),
                initialdir=directory,
                filetypes=[(tr("backup_zip"), "*.zip")],
            )
        )

    def import_directory(self):
        self.restore(
            filedialog.askdirectory(parent=self.root, title=tr("import_title"), mustexist=True)
        )

    def prune(self):
        if messagebox.askyesno(tr("clean_title"), tr("clean_confirm"), parent=self.root):
            store = self.store()
            self.run(store.prune, lambda result: tr("cleaned", count=len(result)))

    def open_save(self):
        self.launcher.open_directory(self.store().root)

    def open_backups(self):
        self.launcher.open_directory(self.store().backups)

    def close(self):
        if not self.busy:
            self.launcher.profile_dialog = None
            self.root.destroy()
