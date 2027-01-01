#!/usr/bin/env python3
"""WE 2.9 web wallpapers and iframes (webwallpaper64 OnBeforeBrowse): a local page with four iframes in its quadrants,
an https site (top left), a data: page (red, top right), a local page (green, bottom left) and a srcdoc (blue, bottom
right), and in the middle a frame without src that the page's script paints yellow; `--redirect` adds an iframe that loads the local page and then sends itself to https://example.com.
`--popup` adds three strips along the bottom edge: left = window.open returned a window (green) or null (red), middle =
that window is still open after 1 s (green / red), right = the popup's own page posted a message to its opener (cyan,
else stays grey).

    web_frames.py make <outdir> [--redirect] [--popup]

Render with render_we.py <outdir> (WE_INSTALL=we29) and render_ours.sh. Needs network access for the https frame.
"""
import json
import os
import sys

PAGE = """<!doctype html><html><head><style>
html, body { margin: 0; width: 100%%; height: 100%%; background: #202020; overflow: hidden; }
iframe { position: absolute; width: 50%%; height: 50%%; border: 0; background: #505050; }
</style></head><body>
<iframe style="left: 0; top: 0" src="https://example.com/"></iframe>
<iframe style="left: 50%%; top: 0" src="data:text/html,<body style='margin:0;background:%%23e02020'></body>"></iframe>
<iframe style="left: 0; top: 50%%" src="inner.html"></iframe>
<iframe style="left: 50%%; top: 50%%" srcdoc="<body style='margin:0;background:#2040e0'></body>"></iframe>
<iframe id="written" style="left: 40%%; top: 40%%; width: 20%%; height: 20%%; border: 4px solid #ffffff"></iframe>
<script>document.getElementById('written').contentDocument.body.style.background = '#e0e020';</script>
%s
</body></html>
"""
POPUP = """<div id="p0" style="position: absolute; left: 0; bottom: 0; width: 33%; height: 8%; background: #505050"></div>
<div id="p1" style="position: absolute; left: 33%; bottom: 0; width: 34%; height: 8%; background: #505050"></div>
<div id="p2" style="position: absolute; left: 67%; bottom: 0; width: 33%; height: 8%; background: #505050"></div>
<script>
function paint(id, ok) { document.getElementById(id).style.background = ok ? '#20e020' : '#e02020'; }
window.addEventListener('message', function (e) {
  if (e.data === 'popup alive') document.getElementById('p2').style.background = '#20e0e0';
});
var popup = null;
try { popup = window.open('popup.html', 'probe', 'width=200,height=200'); } catch (e) { }
paint('p0', !!popup);
setTimeout(function () { paint('p1', !!popup && !popup.closed); }, 1000);
</script>"""
REDIRECT = """<iframe style="left: 25%; top: 70%; width: 50%; height: 25%; border: 4px solid #e020e0" src="hop.html"></iframe>"""


def make(out, redirect, popup):
    os.makedirs(out, exist_ok=True)
    open(os.path.join(out, 'index.html'), 'w').write(PAGE % ((REDIRECT if redirect else '') + (POPUP if popup else '')))
    open(os.path.join(out, 'popup.html'), 'w').write(
        "<body><script>if (window.opener) window.opener.postMessage('popup alive', '*');</script></body>")
    open(os.path.join(out, 'inner.html'), 'w').write("<body style='margin:0;background:#20e020'></body>")
    open(os.path.join(out, 'hop.html'), 'w').write(
        "<body style='margin:0;background:#e020e0'><script>setTimeout(function () { location.href = "
        "'https://example.com/'; }, 500);</script></body>")
    json.dump({'file': 'index.html', 'type': 'web', 'title': 'web frames', 'general': {'properties': {}}},
              open(os.path.join(out, 'project.json'), 'w'))


if __name__ == '__main__':
    a = sys.argv
    if len(a) >= 3 and a[1] == 'make':
        make(a[2], '--redirect' in a, '--popup' in a)
    else:
        sys.exit(__doc__)
