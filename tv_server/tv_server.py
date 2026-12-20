import asyncio
import ssl
import sys
from pathlib import Path

import websockets
from aiohttp import web

# Словарь: websocket -> IP клиента
clients: dict[websockets.ServerConnection, str] = {}

BASE_DIR = Path(sys.argv[0]).parent.resolve()
CERT_FILE = 'enter here'
KEY_FILE = 'enter here'


# ---------- WebSocket сервер (порт 1205) ----------
async def ws_handler(ws: websockets.ServerConnection):
    ip = ws.remote_address[0]
    clients[ws] = ip
    print(f"[WS] Подключён {ip}")
    try:
        async for _ in ws:
            pass
    except websockets.ConnectionClosed:
        pass
    finally:
        clients.pop(ws, None)
        print(f"[WS] Отключён {ip}")


# ---------- HTTP сервер (порт 1203) ----------
async def api_to_ip(request: web.Request):
    data = {}
    if request.method == "POST":
        try:
            data = await request.json()
        except Exception:
            data = {}
    for k in ("ip", "message"):
        if k in request.query:
            data[k] = request.query[k]

    ip = data.get("ip")
    message = data.get("message", "")

    if not ip:
        return web.json_response({"ok": False, "error": "ip is required"}, status=400)

    targets = [ws for ws, c_ip in clients.items() if c_ip == ip]
    if not targets:
        return web.json_response({"ok": False, "error": "no client with this ip"}, status=404)

    sent = 0
    for ws in targets:
        try:
            await ws.send(message)
            sent += 1
        except Exception as e:
            print(f"[WS] Ошибка отправки на {ip}: {e}")

    return web.json_response({"ok": True, "sent": sent})


async def main():
    # SSL-контекст для HTTP
    ssl_ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ssl_ctx.load_cert_chain(certfile=str(CERT_FILE), keyfile=str(KEY_FILE))

    # HTTP (HTTPS)
    app = web.Application()
    app.router.add_route("*", "/api/to_ip", api_to_ip)

    runner = web.AppRunner(app)
    await runner.setup()
    site = web.TCPSite(runner, "127.0.0.1", 1203, ssl_context=ssl_ctx)
    await site.start()
    print(f"[HTTPS] Слушаю 127.0.0.1:1203 (cert={CERT_FILE})")

    # WebSocket (wss)
    async with websockets.serve(
        ws_handler, "0.0.0.0", 1205, ssl=ssl_ctx
    ):
        print(f"[WSS] Слушаю 0.0.0.0:1205 (cert={CERT_FILE})")
        await asyncio.Future()


if __name__ == "__main__":
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        print("Остановлено")
