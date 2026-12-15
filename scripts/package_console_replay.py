"""Inline the local Vite console build for a file:// replay with no network."""
import re
from pathlib import Path

root = Path(__file__).resolve().parents[1]
dist = root / 'host/dashboard/dist'
page = (dist / 'console.html').read_text()
script = re.search(r'<script [^>]*src="/(assets/console-[^"]+.js)"></script>', page)
style = re.search(r'<link [^>]*href="/(assets/console-[^"]+.css)"[^>]*>', page)
assert script and style, 'Build the console with npm run build first'
js = (dist / script[1]).read_text()
js = re.sub(r'^import\s*["\']./modulepreload-polyfill-[^"\']+["\'];', '', js)
assert not js.startswith('import') and '</script' not in js.lower()
page = page.replace(script[0], '<script type="module">'+js+'</script>')
page = page.replace(style[0], '<style>'+(dist / style[1]).read_text()+'</style>')
page = re.sub('<link rel="modulepreload"[^>]*>', '', page)
out = root / 'submission/Guardian-Red-Light.html'
out.parent.mkdir(exist_ok=True)
out.write_text(page)
print(out)
