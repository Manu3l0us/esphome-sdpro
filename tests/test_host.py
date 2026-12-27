"""Drive the component with geekmagic-hacs' own device code and compare pixels.

Usage: python tests/test_host.py <path to the geekmagic-hacs checkout>
"""
import asyncio, io, os, signal, subprocess, sys, time, types
from pathlib import Path

import aiohttp
from PIL import Image, ImageChops, ImageFilter, ImageStat

HACS = Path(sys.argv[1]); ROOT = Path(__file__).parent.parent; BUILD = ROOT / "tests/build"; PORT = 18080
BUILD.mkdir(exist_ok=True)
C = ROOT / "components/geekmagic_frame"
subprocess.run(["gcc", "-O1", "-g", "-fsanitize=address,undefined", "-c", C / "tjpgd.c", "-o", BUILD / "tjpgd.o"], check=True)
subprocess.run(["g++", "-std=gnu++20", "-O1", "-g", "-fsanitize=address,undefined", f"-I{ROOT}/tests/stubs", f"-I{C}",
                ROOT / "tests/host_main.cpp", C / "geekmagic_frame.cpp", BUILD / "tjpgd.o", "-o", BUILD / "host"], check=True)

# Import the integration's device layer without Home Assistant.
pkg = types.ModuleType("geekmagic"); pkg.__path__ = [str(HACS / "custom_components/geekmagic")]
sys.modules["geekmagic"] = pkg
from geekmagic.device import GeekMagicDevice  # noqa: E402

proc = subprocess.Popen([BUILD / "host", str(PORT), BUILD / "s.tmp", BUILD / "s.raw"])
time.sleep(0.8)


def screen():
    raw = BUILD / "s.raw"; raw.unlink(missing_ok=True); proc.send_signal(signal.SIGUSR1)
    for _ in range(100):
        if raw.exists(): break
        time.sleep(0.02)
    # The panel shows the top 6 bits of each byte.
    return Image.frombytes("RGB", (240, 240), bytes((v >> 2) * 255 // 63 for v in raw.read_bytes()))


def jpeg(im, **kw):
    b = io.BytesIO(); im.save(b, "JPEG", **{"quality": 92, "subsampling": 0, **kw}); return b.getvalue()


def diff(a, b): return max(ImageStat.Stat(ImageChops.difference(a, b)).mean)


def seen(im): return im.filter(ImageFilter.GaussianBlur(1.5))  # dither blends at viewing distance


def check(name, ok, info=""):
    print(("PASS " if ok else "FAIL ") + name, info); FAILS.extend([] if ok else [name])


FAILS = []


async def main():
    screen().save(BUILD / "status.png")
    dev = GeekMagicDevice(f"127.0.0.1:{PORT}")
    r = await dev.test_connection(); check("test_connection", r.success, r)
    await dev.detect_model(); check("detected as Ultra", str(dev.model) == "ultra", dev.model)
    try: await dev.get_state(); check("state unreadable before the first frame", False)
    except aiohttp.ClientResponseError as e: check("state unreadable before the first frame", e.status == 500)
    async def draw_samples(mode):
        sizes, worst = [], 0
        for p in sorted((HACS / "samples").glob("[012][0-9]_*.png")):
            im = Image.open(p).convert("RGB").resize((240, 240)); data = jpeg(im); sizes.append(len(data))
            await dev.upload_and_display(data, "dashboard.jpg")
            worst = max(worst, diff(seen(screen()), seen(Image.open(io.BytesIO(data)).convert("RGB"))))
        check(f"{len(sizes)} sample dashboards drawn correctly, {mode}", worst < 1.5, f"worst mean error {worst:.2f}/255, JPEG {min(sizes)}-{max(sizes)} B, avg {sum(sizes)//len(sizes)}")
        return data
    data = await draw_samples("buffered")
    last = screen(); last.save(BUILD / "last.png")
    check("state after a frame", (await dev.get_state()).theme == 3)
    await dev.set_brightness(66); check("brightness round trip", await dev.get_brightness() == 66)
    await dev.set_brightness(0); check("brightness 0 is off", await dev.get_brightness() == 0)

    async def rejected(name, data, fn="x.jpg"):
        try: await dev.profile.upload(data, fn); check(name, False)
        except aiohttp.ClientError as e: check(name, diff(screen(), last) == 0, getattr(e, "status", e))
    gif = io.BytesIO(); Image.new("RGB", (240, 240)).save(gif, "GIF")
    await rejected("GIF refused, screen kept", gif.getvalue(), "dashboard.gif")
    await rejected("wrong size refused, screen kept", jpeg(Image.new("RGB", (480, 272))))
    await rejected("progressive JPEG refused, screen kept", jpeg(last, progressive=True))
    await rejected("empty upload refused, screen kept", b"")
    check("still healthy after refusals", (await dev.get_state()).theme == 3)

    # Connection lost halfway through a frame.
    body = b'--b\r\nContent-Disposition: form-data; name="file"; filename="d.jpg"\r\n\r\n' + data

    async def lose_connection():
        _, w = await asyncio.open_connection("127.0.0.1", PORT)
        w.write(b"POST /doUpload?dir=/image/ HTTP/1.1\r\nContent-Type: multipart/form-data; boundary=b\r\nContent-Length: %d\r\n\r\n" % len(body) + body[:len(body) // 2])
        await w.drain(); w.close(); await asyncio.sleep(0.3)

    before = screen(); await lose_connection()
    check("buffered: broken frame leaves the screen alone", diff(screen(), before) == 0 and (await dev.get_state()).theme == 3)
    proc.send_signal(signal.SIGUSR2); await asyncio.sleep(0.1)
    await draw_samples("streamed"); await lose_connection()
    try: await dev.get_state(); check("streamed: broken frame asks for a new one", False)
    except aiohttp.ClientResponseError as e: check("streamed: broken frame asks for a new one", e.status == 500)
    await dev.upload_and_display(data, "dashboard.jpg"); check("recovers with the next frame", (await dev.get_state()).theme == 3)

    # Slow link: small pieces with pauses.
    _, w = await asyncio.open_connection("127.0.0.1", PORT); r2 = _
    w.write(b"POST /doUpload HTTP/1.1\r\nContent-Type: multipart/form-data; boundary=b\r\nContent-Length: %d\r\n\r\n" % len(body))
    for i in range(0, len(body), 536): w.write(body[i:i + 536]); await w.drain(); await asyncio.sleep(0.003)
    check("slow upload in 536 B pieces", b"200 OK" in await r2.read(64)); w.close()

    # A spare connection that never sends anything must not block for long.
    _, w = await asyncio.open_connection("127.0.0.1", PORT); t = time.time(); await dev.get_state()
    check("idle connection dropped", time.time() - t < 2.6, f"{time.time() - t:.1f} s"); w.close()
    # A request sent while an update blocks the clock must be cut off at the restart, not
    # left waiting. (On a raw socket: aiohttp would retry, and this clock does not restart.)
    proc.send_signal(signal.SIGHUP); await asyncio.sleep(0.2); t = time.time()
    r2, w = await asyncio.open_connection("127.0.0.1", PORT); w.write(b"GET /space.json HTTP/1.1\r\n\r\n")
    try: got = await asyncio.wait_for(r2.read(64), 5) or "closed"
    except ConnectionResetError: got = "reset"
    except TimeoutError: got = "timed out"
    check("restart drops waiting requests", got in ("reset", "closed"), f"{got} after {time.time() - t:.1f} s"); w.close()
    await dev.set_theme(1); check("built-in theme shows status page", (await dev.get_state()).theme == 1 and diff(screen(), Image.open(BUILD / "status.png")) == 0)
    await dev.close(); check("no crash or memory error", proc.poll() is None)


try: asyncio.run(main())
finally: proc.kill()
sys.exit(bool(FAILS))
