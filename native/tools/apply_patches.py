"""Bring third_party/BaileysCPP to its submodule commit plus native/patches.

The patches are a series: EchoHelper's Windows commits for BaileysCPP (its
fork's win32 branch), then ours. Later ones touch lines earlier ones changed,
so "does this one patch apply in reverse" says nothing about whether the
series is in; the series is tracked as a whole instead:

  - a clean tree (exactly the submodule commit): every patch is applied in
    order, and a copy of the series is kept in the submodule's git directory
    (wauwp-applied/, outside the working tree, so it does not dirty it);
  - a tree with that same series applied: nothing to do;
  - a tree with an older series applied (patches added or changed since): the
    old copy is taken out in reverse order, then the new series goes in;
  - anything else (local edits, files of one's own): refused, with what to do.

Only the files the series itself creates are ever deleted: leftovers of it
(say, after `git checkout -- .`) before applying, and its half-applied state
when a patch fails. Nothing else in the submodule is touched.

    python apply_patches.py <BaileysCPP dir> <patches dir>
"""

import glob
import os
import shutil
import subprocess
import sys


def git(repo, *args, check=True):
    return subprocess.run(["git", "-C", repo] + list(args), capture_output=True, text=True, check=check)


def read(path):
    with open(path, "rb") as f:
        return f.read()


def created_by(repo, patches):
    """Paths (relative, forward slashes) that the patches create."""
    paths = set()
    for p in patches:
        out = git(repo, "apply", "--summary", p, check=False).stdout
        for line in out.splitlines():
            parts = line.split()
            # " create mode 100644 src/net/sockets.cpp"
            if len(parts) >= 4 and parts[0] == "create" and parts[1] == "mode":
                paths.add(parts[3])
    return paths


def untracked(repo):
    out = git(repo, "ls-files", "--others", "--exclude-standard").stdout
    return {l.strip() for l in out.splitlines() if l.strip()}


def remove(repo, paths):
    for rel in paths:
        full = os.path.join(repo, rel.replace("/", os.sep))
        if os.path.isfile(full):
            os.remove(full)


def reset_hint(repo):
    return ("reset the submodule: git -C %s checkout -- .  (local edits are lost; the series' own new files "
            "are removed by the next build)" % repo)


def main(argv):
    if len(argv) != 3:
        print(__doc__)
        return 2
    repo, patches_dir = os.path.abspath(argv[1]), os.path.abspath(argv[2])
    series = sorted(glob.glob(os.path.join(patches_dir, "BaileysCPP-*.patch")))
    gitdir = git(repo, "rev-parse", "--absolute-git-dir").stdout.strip()
    applied_dir = os.path.join(gitdir, "wauwp-applied")
    applied = sorted(glob.glob(os.path.join(applied_dir, "*.patch")))

    def same_series():
        return [os.path.basename(p) for p in applied] == [os.path.basename(p) for p in series] and all(
            read(a) == read(b) for a, b in zip(applied, series))

    ours = created_by(repo, series) | created_by(repo, applied)

    def tracked_clean():
        return git(repo, "diff", "--quiet", "HEAD", check=False).returncode == 0

    if not tracked_clean() and applied and same_series():
        return 0
    if not tracked_clean() and applied:
        for p in reversed(applied):
            r = git(repo, "apply", "-R", p, check=False)
            if r.returncode != 0:
                print("cannot take out the previously applied %s:\n%s" % (os.path.basename(p), r.stderr))
                print(reset_hint(repo))
                return 1
        shutil.rmtree(applied_dir, ignore_errors=True)
    if not tracked_clean():
        print("third_party/BaileysCPP has local changes that are not native/patches.")
        print("Keep them as a patch in native/patches, or " + reset_hint(repo))
        return 1

    # Leftovers of the series (untracked files it creates) would make
    # "already exists in working directory"; files of anyone else stop us.
    foreign = sorted(untracked(repo) - ours)
    if foreign:
        print("third_party/BaileysCPP has files that are not the submodule's or the series': " +
              ", ".join(foreign[:10]) + (" ..." if len(foreign) > 10 else ""))
        print("Move them out (or into a patch in native/patches) and build again.")
        return 1
    remove(repo, untracked(repo) & ours)

    for p in series:
        r = git(repo, "apply", "--whitespace=nowarn", p, check=False)
        if r.returncode != 0:
            print("%s does not apply:\n%s" % (os.path.basename(p), r.stderr))
            # Leave a clean tree behind, not half a series - and only the
            # series' own files go.
            git(repo, "checkout", "--", ".", check=False)
            remove(repo, untracked(repo) & ours)
            return 1
        print("applied " + os.path.basename(p))
    shutil.rmtree(applied_dir, ignore_errors=True)
    os.makedirs(applied_dir)
    for p in series:
        shutil.copy(p, applied_dir)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
