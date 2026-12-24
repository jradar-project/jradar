# SPDX-License-Identifier: GPL-3.0-or-later
# Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
"""PlatformIO step: compresses the web page into a header in the build folder."""
import gzip
import pathlib

Import("env")  # noqa: F821

source = pathlib.Path(env.subst("$PROJECT_DIR")) / "web" / "index.html"  # noqa: F821
folder = pathlib.Path(env.subst("$BUILD_DIR")) / "generated"  # noqa: F821
folder.mkdir(parents=True, exist_ok=True)
data = gzip.compress(source.read_bytes(), 9, mtime=0)
text = (
    "#pragma once\n#include <cstdint>\nconstexpr uint8_t kWebPage[] = {"
    + ",".join(map(str, data))
    + "};\n"
)
target = folder / "web_page.h"
if not target.exists() or target.read_text() != text:
    target.write_text(text)
env.Append(CPPPATH=[str(folder)])  # noqa: F821
