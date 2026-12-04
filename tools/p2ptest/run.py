import os
import shutil
import socket
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
HOST = os.path.join(ROOT, "host")
WORKER = os.path.join(ROOT, "cloud", "gt-rooms", "test", "local.mjs")
LOCAL = "127.0.0.1"
CODE_WAIT_S = 30
CROWD_WAIT_S = 90
STEP_TIMEOUT_S = 120
PLAYERS = 6
GUESTS = PLAYERS - 1
MSYS_GCC = os.path.join("C:" + os.sep, "msys64", "mingw32", "bin", "gcc.exe")
MEMBER_HOLD_MS = 40000
CROWD_HOLD_MS = 12000
CROWD_RUNS = 3
SLOW_MS = 600


def free_port(kind):
    s = socket.socket(socket.AF_INET, kind)
    s.bind((LOCAL, 0))
    port = s.getsockname()[1]
    s.close()
    return port


def compiler():
    if os.environ.get("CC"):
        return os.environ["CC"]
    return MSYS_GCC if os.name == "nt" and os.path.exists(MSYS_GCC) else "gcc"


def build(out):
    exe = os.path.join(out, "p2ptest.exe" if os.name == "nt" else "p2ptest")
    shims = os.path.join(HOST, "shims")
    cmd = [compiler(), "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Wshadow", "-DGT_DEV=1",
           "-iquote", os.path.join(HOST, "core"), "-iquote", shims, "-iquote", os.path.join(ROOT, "runtime"),
           "-iquote", os.path.join(HOST, "games", "gtracing"),
           os.path.join(HERE, "p2ptest.c"), os.path.join(shims, "p2pnet.c"), os.path.join(shims, "http.c"),
           os.path.join(shims, "portmap.c"), "-o", exe]
    cmd += ["-lws2_32", "-liphlpapi", "-lwinhttp"] if os.name == "nt" else [
        "-D_GNU_SOURCE", "-D_FILE_OFFSET_BITS=64", "-ldl", "-lpthread"]
    env = dict(os.environ)
    if os.path.isabs(cmd[0]):
        env["PATH"] = os.path.dirname(cmd[0]) + os.pathsep + env.get("PATH", "")
    r = subprocess.run(cmd, capture_output=True, text=True, env=env)
    print(r.stdout + r.stderr, end="")
    if r.returncode:
        sys.exit("build failed")
    return exe


def run(exe, args, env, wait=True):
    p = subprocess.Popen([exe] + args, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if not wait:
        return p
    out, _ = p.communicate(timeout=STEP_TIMEOUT_S)
    return p.returncode, out


def read_until(p, prefix, secs):
    end = time.time() + secs
    lines = []
    while time.time() < end:
        line = p.stdout.readline()
        if not line:
            break
        lines.append(line)
        if line.startswith(prefix):
            return line[len(prefix):].strip(), lines
    return None, lines


def read_code(p):
    return read_until(p, "CODE ", CODE_WAIT_S)


def crowd(exe, env):
    h = run(exe, ["crowd", str(PLAYERS), str(GUESTS), str(CROWD_HOLD_MS)], dict(env, GT_PLAYER_NAME="Crowd"), wait=False)
    room, lines = read_code(h)
    print("".join(lines), end="")
    if not room:
        h.kill()
        print("%d players: FAIL (no room)" % PLAYERS)
        return 1
    members = [run(exe, ["member", room, str(MEMBER_HOLD_MS)], dict(env, GT_PLAYER_NAME="G%d" % i), wait=False)
               for i in range(GUESTS)]
    seen, lines = read_until(h, "PLAYERS ", CROWD_WAIT_S)
    print("".join(lines), end="")
    code, text = run(exe, ["full", room], env)
    print(text, end="")
    h_text, _ = h.communicate(timeout=STEP_TIMEOUT_S)
    print(h_text, end="")
    bad = 0
    for m in members:
        m_text, _ = m.communicate(timeout=STEP_TIMEOUT_S)
        if m.returncode:
            bad += 1
            print(m_text, end="")
    ok = seen == "%d/%d" % (PLAYERS, PLAYERS) and code == 0 and h.returncode == 0 and not bad
    print("%d players (1 host + %d guests), the %dth turned away: %s" % (PLAYERS, GUESTS, PLAYERS + 1, "PASS" if ok else "FAIL"))
    return 0 if ok else 1


def slots(exe, env):
    h = run(exe, ["slots"], dict(env, GT_PLAYER_NAME="Slots"), wait=False)
    room, lines = read_code(h)
    print("".join(lines), end="")
    if not room:
        h.kill()
        print("Slots sync: FAIL (no room)")
        return 1
    c1, t1 = run(exe, ["listed", "Slots", "1", str(PLAYERS)], env)
    print(t1, end="")
    size, lines = read_until(h, "MAX ", CODE_WAIT_S)
    print("".join(lines), end="")
    c2, t2 = run(exe, ["listed", "Slots", "1", "4"], env)
    print(t2, end="")
    h_text, _ = h.communicate(timeout=STEP_TIMEOUT_S)
    print(h_text, end="")
    ok = c1 == 0 and size == "4" and c2 == 0 and h.returncode == 0
    print("Slots sync (1/%d -> 1/4 in the list): %s" % (PLAYERS, "PASS" if ok else "FAIL"))
    return 0 if ok else 1


def main():
    out = tempfile.mkdtemp(prefix="p2ptest")
    procs = []
    fails = 0
    try:
        exe = build(out)
        stun_port, lobby_port = free_port(socket.SOCK_DGRAM), free_port(socket.SOCK_STREAM)
        procs.append(subprocess.Popen([sys.executable, "-I", os.path.join(HERE, "stun_server.py"), str(stun_port)],
                                      stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
        procs.append(subprocess.Popen(["node", WORKER, "serve", "--port", str(lobby_port)],
                                      stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
        time.sleep(1.5)
        env = dict(os.environ, GT_MULTIPLAYER="1", GT_PORTMAP="0", GT_P2P_PORT="0", GT_LOBBY_URL="http://%s:%d" % (LOCAL, lobby_port),
                   GT_STUN_SERVER="%s:%d" % (LOCAL, stun_port))

        code, text = run(exe, ["unit"], env)
        print(text, end="")
        fails += code != 0

        for kind, how in (("private", "code"), ("public", "list")):
            host_env = dict(env, GT_PLAYER_NAME="Host")
            h = run(exe, ["host"] + (["private"] if kind == "private" else []), host_env, wait=False)
            room, lines = read_code(h)
            print("".join(lines), end="")
            if not room:
                print("FAIL: no room code from the %s host" % kind)
                h.kill()
                fails += 1
                continue
            g_code, g_text = run(exe, ["guest", how, room if how == "code" else "Host"], dict(env, GT_PLAYER_NAME="Guest"))
            print(g_text, end="")
            h_text, _ = h.communicate(timeout=STEP_TIMEOUT_S)
            print(h_text, end="")
            fails += g_code != 0 or h.returncode != 0
            print("%s room, join by %s: %s" % (kind, how, "PASS" if g_code == 0 and h.returncode == 0 else "FAIL"))

        h = run(exe, ["host", "private"], env, wait=False)
        room, lines = read_code(h)
        h.kill()
        h.wait()
        if room:
            code, text = run(exe, ["timeout", room], env)
            print(text, end="")
            fails += code != 0
            print("punch timeout: %s" % ("PASS" if code == 0 else "FAIL"))
        else:
            fails += 1
        code, text = run(exe, ["missing", "ZZZZZZ"], env)
        print(text, end="")
        fails += code != 0
        print("unknown code: %s" % ("PASS" if code == 0 else "FAIL"))
        code, text = run(exe, ["quit"], env)
        print(text, end="")
        room = next((ln.split()[1] for ln in text.splitlines() if ln.startswith("CODE ")), None)
        gone, g_text = run(exe, ["missing", room or "NOCODE"], env)
        print(g_text, end="")
        ok = code == 0 and room and gone == 0
        fails += not ok
        print("closing the game closes the room at once: %s" % ("PASS" if ok else "FAIL"))
        slow_port = free_port(socket.SOCK_STREAM)
        procs.append(subprocess.Popen(["node", WORKER, "serve", "--port", str(slow_port), "--delay", str(SLOW_MS)],
                                      stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
        time.sleep(1.5)
        slow = dict(env, GT_LOBBY_URL="http://%s:%d" % (LOCAL, slow_port))
        for when, where in (("early", slow), ("back", env)):
            code, text = run(exe, ["leave", when], dict(where, GT_PLAYER_NAME="Leaver"))
            gone, g_text = run(exe, ["unlisted", "Leaver"], where)
            print(text + g_text, end="")
            ok = code == 0 and gone == 0
            fails += not ok
            print("closing the game (%s) leaves no room: %s" % (when, "PASS" if ok else "FAIL"))
        fails += slots(exe, env)
        fails += sum(crowd(exe, env) for _ in range(CROWD_RUNS))
    finally:
        for p in procs:
            p.kill()
            p.wait()
        shutil.rmtree(out, ignore_errors=True)
    print("p2ptest: %s" % ("PASS" if not fails else "%d FAILED" % fails))
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
