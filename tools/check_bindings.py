"""Cross-check every {Binding path} used in XAML against the Qt backend headers.

Resolution follows bridge/Proxies.cpp: a Q_PROPERTY first, then a public slot or
Q_INVOKABLE taking 0 or 1 arguments, then a model role from roleNames(), then the
"row" pseudo-property. For a command it also reports the bool can<Name> guard that
Command="{Binding fn}" reads, because a guard whose name does not match leaves the
button permanently enabled and nothing says so at build or run time.

    python tools/check_bindings.py [other-project-root ...]

Exits non-zero if any binding does not resolve. Regex over the sources, not a
compiler: it is a guard against renames, not a parser.
"""

import io, os, re, sys

# The project this file lives in, plus any other root given on the command line.
ROOTS = {}
_here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROOTS[os.path.basename(_here)] = _here
for _arg in sys.argv[1:]:
    ROOTS[os.path.basename(os.path.abspath(_arg))] = os.path.abspath(_arg)

PROP = re.compile(r"Q_PROPERTY\s*\(\s*([A-Za-z_][\w:<>\*\s]*?)\s*\*?\s*(\w+)\s+(READ|MEMBER)")
INVOKABLE = re.compile(r"Q_INVOKABLE\s+[\w:<>\*&\s]*?\s(\w+)\s*\(([^)]*)\)")
ROLES = re.compile(r'\{\s*(\w+)\s*,\s*"([^"]+)"')
ROLE_BYTES = re.compile(r'roles\.insert\s*\(\s*(\w+)\s*,\s*"([^"]+)"')


# Where the Qt objects XAML binds to live, newest layout first. The sibling
# QtXAML project still has the old flat one, and this script is run against it
# too, so both are recognised rather than one being assumed.
BACKEND_DIRS = [("src", "client"), ("src", "core"), ("app", "Backend")]
XAML_DIRS = [("src", "app", "pages"), ("app", "Pages")]


def _files(root, dirs, suffix):
    """Every *suffix* file under whichever of *dirs* exist, recursively."""
    out = []
    for parts in dirs:
        base = os.path.join(root, *parts)
        if not os.path.isdir(base):
            continue
        for folder, _, names in os.walk(base):
            out += [os.path.join(folder, n) for n in sorted(names) if n.endswith(suffix)]
    return out


def scan(root):
    props, cmds, roles = {}, {}, set()
    for path in _files(root, BACKEND_DIRS, ".h"):
        text = io.open(path, encoding="utf-8", errors="replace").read()
        for m in PROP.finditer(text):
            props[m.group(2)] = m.group(1)
        for m in INVOKABLE.finditer(text):
            args = [a for a in m.group(2).split(",") if a.strip()]
            cmds.setdefault(m.group(1), set()).add(len(args))
        # public slots: everything up to the next access specifier
        for block in re.findall(r"public Q_SLOTS:(.*?)(?:\n\s*(?:private|protected|public|signals|Q_SIGNALS)\b|\Z)",
                                text, re.S):
            for m in re.finditer(r"(\w+)\s*\(([^)]*)\)\s*;", block):
                args = [a for a in m.group(2).split(",") if a.strip()]
                cmds.setdefault(m.group(1), set()).add(len(args))
    for path in _files(root, BACKEND_DIRS, ".cpp"):
        text = io.open(path, encoding="utf-8", errors="replace").read()
        if "roleNames" in text:
            for m in ROLES.finditer(text):
                roles.add(m.group(2))
            for m in ROLE_BYTES.finditer(text):
                roles.add(m.group(2))
    return props, cmds, roles


def bindings(root):
    found = set()
    for path in _files(root, XAML_DIRS, ".xaml"):
        text = io.open(path, encoding="utf-8", errors="replace").read()
        for m in re.finditer(r"Binding\s+([A-Za-z0-9_.]+)", text):
            found.add(m.group(1))
    return sorted(found)


problems = 0
for name, root in ROOTS.items():
    props, cmds, roles = scan(root)
    print("== %s ==" % name)
    print("   properties: %d   invokables/slots: %d   roles: %s"
          % (len(props), len(cmds), ", ".join(sorted(roles)) or "-"))
    for path in bindings(root):
        leaf = path.split(".")[-1]
        if leaf in props:
            kind = "property  (%s)" % props[leaf]
        elif leaf in cmds:
            guard = "can" + leaf[0].upper() + leaf[1:]
            if guard in props:
                kind = "command   guard %s -> %s" % (guard, props[guard])
                if props[guard].strip() != "bool":
                    kind += "   !! guard is not bool, button stays enabled"
                    problems += 1
            else:
                kind = "command   (no guard, always enabled)"
            if not ({0, 1} & cmds[leaf]):
                kind += "   !! only overloads with %s args, Execute does nothing" % sorted(cmds[leaf])
                problems += 1
        elif leaf in roles:
            kind = "model role"
        elif leaf == "row":
            kind = "row pseudo-property"
        else:
            kind = "UNRESOLVED"
            problems += 1
        print("   %-26s %s" % (path, kind))
    print()

print("problems:", problems)
sys.exit(1 if problems else 0)
