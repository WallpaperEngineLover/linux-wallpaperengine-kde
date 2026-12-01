#!/usr/bin/env python3
"""The three files that get new workshop items onto the library, made from the candidates file.

    make_install_files.py --heading "Third search" [--out /workspace] [--suffix new]
    make_install_files.py --ids ids.txt [--out /workspace] [--suffix new]

Reads the ids of `workshop_candidates.md` (every `?id=<id>` after a `## <heading>` line, items already installed are left out) or one id
per line from a file, and writes into --out:

  subscribe_workshop<suffix>.js     paste into the browser console on a steamcommunity.com page while logged in: subscribes one item
                                    every 0.7 s, logs `n/total subscribed <id>` per item, waits 20 s and retries on HTTP 429
  workshop_mounts_<suffix>.txt      `- <host path>/<id>:<sandbox path>/<id>` lines for the container's mount list (host paths of the
                                    user's machine, sandbox paths of this container)
  workshop_download<suffix>.steamcmd   steamcmd script, edit the `login` line first

The files live outside the repo and are lost when the container is rebuilt: run this again from the candidates file.
After the user says the items are installed: `scan.py`, `regress.py run --types scene --ids ...`, live WE capture (README), `library_usage.py`.
"""
import argparse
import json
import os
import re

WORKSHOP_SANDBOX = '/workspace/SteamLibrary/steamapps/workshop/content/431960'
WORKSHOP_HOST = '/mnt/HolosFields/SteamLibrary/steamapps/workshop/content/431960'
HERE = os.path.dirname(os.path.abspath(__file__))

JS = '''// Run in the browser console on any steamcommunity.com page while logged in. Subscribes to %d items and logs each one.
// The console shows "Promise {<pending>}" right away, that is normal: watch for the "subscribed" lines below it.
(async () => {
  const ids = %s;
  const sessionid = g_sessionID;
  const sleep = ms => new Promise(r => setTimeout(r, ms));
  let ok = 0;
  console.log('starting, ' + ids.length + ' items');
  for (let n = 0; n < ids.length; n++) {
    const id = ids[n];
    for (let attempt = 0; attempt < 4; attempt++) {
      try {
        const res = await fetch('https://steamcommunity.com/sharedfiles/subscribe', {
          method: 'POST',
          headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
          body: 'id=' + id + '&appid=431960&sessionid=' + sessionid,
          credentials: 'include',
        });
        if (res.status === 429) { console.warn(id, '429, waiting 20 s'); await sleep(20000); continue; }
        const json = await res.json().catch(() => ({}));
        if (json.success === 1 || json.success === true) { ok++; console.log((n + 1) + '/' + ids.length, 'subscribed', id); }
        else console.warn((n + 1) + '/' + ids.length, 'FAILED', id, res.status, JSON.stringify(json));
        break;
      } catch (e) { console.warn(id, 'error', e); await sleep(3000); }
    }
    await sleep(700);
  }
  console.log('done: subscribed ' + ok + ' of ' + ids.length);
})();
'''


def ids_after_heading(heading):
    text = open(os.path.join(HERE, 'workshop_candidates.md')).read()
    start = text.index('## ' + heading)
    nxt = text.find('\n## ', start + 3)
    section = text[start:nxt if nxt > 0 else len(text)]
    return list(dict.fromkeys(re.findall(r'id=(\d+)', section)))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--heading')
    parser.add_argument('--ids')
    parser.add_argument('--out', default='/workspace')
    parser.add_argument('--suffix', default='new')
    args = parser.parse_args()
    ids = ids_after_heading(args.heading) if args.heading else open(args.ids).read().split()
    installed = set(os.listdir(WORKSHOP_SANDBOX)) if os.path.isdir(WORKSHOP_SANDBOX) else set()
    ids = [i for i in ids if i not in installed or not os.listdir(os.path.join(WORKSHOP_SANDBOX, i))]
    os.makedirs(args.out, exist_ok=True)
    open(os.path.join(args.out, 'subscribe_workshop%s.js' % args.suffix.replace('new', '', 1)), 'w').write(JS % (len(ids), json.dumps(ids)))
    open(os.path.join(args.out, 'workshop_mounts_%s.txt' % args.suffix), 'w').write(
        ''.join('- %s/%s:%s/%s\n' % (WORKSHOP_HOST, i, WORKSHOP_SANDBOX, i) for i in ids).replace('\\\n', '\n'))
    open(os.path.join(args.out, 'workshop_download%s.steamcmd' % args.suffix.replace('new', '', 1)), 'w').write(
        '@ShutdownOnFailedCommand 0\n@NoPromptForPassword 1\nlogin <your steam user>\n'.replace('\\\n', '\n')
        + ''.join('workshop_download_item 431960 %s\n' % i for i in ids).replace('\\\n', '\n') + 'quit\n')
    print('%d ids not installed yet -> %s' % (len(ids), args.out))


if __name__ == '__main__':
    main()
