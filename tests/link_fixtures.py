"""Create a link to an existing target inside an isolated test directory."""

from contextlib import contextmanager
import os
import subprocess


@contextmanager
def linked_entry(link, target):
    if os.name == "nt":
        # A directory junction exercises reparse points without symlink privileges
        assert target.is_dir()
        relative = os.path.relpath(target, link.parent)
        subprocess.run(
            ["cmd.exe", "/d", "/c", "mklink", "/J", link.name, relative],
            cwd=link.parent,
            check=True,
            timeout=10,
        )
    else:
        link.symlink_to(target, target_is_directory=target.is_dir())
    try:
        assert link.samefile(target)
        yield
    finally:
        if os.name == "nt":
            link.rmdir()
        else:
            link.unlink()
