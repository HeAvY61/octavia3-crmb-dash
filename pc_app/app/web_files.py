"""The files of the page. Only what is in the web folder at start can be asked for."""
import os

TYPES = {".html": "text/html; charset=utf-8", ".css": "text/css; charset=utf-8", ".js": "text/javascript; charset=utf-8",
         ".json": "application/json"}


def list_files(folder):
    """{address: (path, content type)}; "/" is index.html."""
    found = {}
    for where, _, names in os.walk(folder):
        for name in names:
            kind = TYPES.get(os.path.splitext(name)[1])
            if kind:
                path = os.path.join(where, name)
                found["/" + os.path.relpath(path, folder).replace(os.sep, "/")] = (path, kind)
    if "/index.html" in found:
        found["/"] = found.pop("/index.html")
    return found
