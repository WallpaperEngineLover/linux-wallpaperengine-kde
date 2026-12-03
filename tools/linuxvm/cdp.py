#!/usr/bin/env python3
# cdp.py [--port N] <js expression> - evaluates JavaScript in an Electron app's page over the DevTools protocol and
# prints the (awaited) result as JSON. cdp.py [--port N] --shot <png> [WxH] saves a picture of the page laid out at
# that size (default 1280x800), for README and guide screenshots. Start the app with --remote-debugging-port=N (default 9222). Standard library
# only, so it runs in a bare VM: e.g. `cdp.py "window.electronAPI.lwe.killAll()"` against we_manager.
import base64, json, os, socket, struct, sys, urllib.request


def recv_exact(s, n):
    data = b''
    while len(data) < n:
        chunk = s.recv(n - len(data))
        if not chunk:
            raise EOFError('DevTools connection closed')
        data += chunk
    return data


def send_frame(s, text):
    payload = text.encode()
    header = bytes([0x81])
    if len(payload) < 126:
        header += bytes([0x80 | len(payload)])
    elif len(payload) < 65536:
        header += bytes([0x80 | 126]) + struct.pack('>H', len(payload))
    else:
        header += bytes([0x80 | 127]) + struct.pack('>Q', len(payload))
    mask = os.urandom(4)
    s.sendall(header + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(payload)))


def recv_message(s):
    message = b''
    while True:
        first, second = recv_exact(s, 2)
        length = second & 0x7f
        if length == 126:
            length = struct.unpack('>H', recv_exact(s, 2))[0]
        elif length == 127:
            length = struct.unpack('>Q', recv_exact(s, 8))[0]
        message += recv_exact(s, length)
        if first & 0x80:
            return message.decode()


def call(s, number, method, params):
    send_frame(s, json.dumps({'id': number, 'method': method, 'params': params}))
    while True:
        reply = json.loads(recv_message(s))
        if reply.get('id') == number:
            return reply.get('result', {})


def screenshot(s, path, size):
    width, height = (int(v) for v in size.split('x'))
    # the size override only lasts as long as this connection
    call(s, 1, 'Emulation.setDeviceMetricsOverride',
         {'width': width, 'height': height, 'deviceScaleFactor': 1, 'mobile': False})
    call(s, 2, 'Runtime.evaluate', {'expression': 'new Promise(done => setTimeout(done, 4000))', 'awaitPromise': True})
    picture = call(s, 3, 'Page.captureScreenshot', {'format': 'png'})
    with open(path, 'wb') as out:
        out.write(base64.b64decode(picture['data']))


def main():
    args = sys.argv[1:]
    port = 9222
    if args[:1] == ['--port']:
        port, args = int(args[1]), args[2:]
    targets = json.load(urllib.request.urlopen('http://127.0.0.1:%d/json' % port))
    page = next(t for t in targets if t.get('type') == 'page')
    host_port, path = page['webSocketDebuggerUrl'].split('://', 1)[1].split('/', 1)
    host, ws_port = host_port.split(':')
    s = socket.create_connection((host, int(ws_port)))
    key = base64.b64encode(os.urandom(16)).decode()
    s.sendall(('GET /%s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
               'Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n' % (path, host_port, key)).encode())
    response = b''
    while b'\r\n\r\n' not in response:
        response += s.recv(1)
    if b' 101 ' not in response.split(b'\r\n')[0]:
        raise RuntimeError(response.decode(errors='replace'))
    if args[0] == '--shot':
        screenshot(s, args[1], args[2] if len(args) > 2 else '1280x800')
        return
    result = call(s, 1, 'Runtime.evaluate', {'expression': args[0], 'awaitPromise': True, 'returnByValue': True})
    if 'exceptionDetails' in result:
        print(json.dumps(result['exceptionDetails'].get('exception', result['exceptionDetails'])), file=sys.stderr)
        sys.exit(1)
    print(json.dumps(result.get('result', {}).get('value')))


main()
