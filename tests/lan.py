"""Copies that play with each other over the network: lan.py PROGRAM DISCS FOLDER. To be run by hidden-desktop.sh, which has no network
but the computer's own. Beside them a stranger sends them nonsense."""
import os
import random
import re
import signal
import socket
import struct
import subprocess
import sys
import time

program, discs, work = sys.argv[1:]
passed = failed = 0


def check(good, what):
    global passed, failed
    if good: passed += 1
    else:
        failed += 1
        print("FAILED: network:", what, flush=True)


def start(name, game, *options, script="300 menu\n", **more):
    folder = f"{work}/{name}"
    os.makedirs(folder, exist_ok=True)
    with open(f"{folder}/script", "w") as file: file.write(script)
    env = dict(os.environ, SDL_AUDIO_DRIVER="dummy", HOME=folder, XDG_CONFIG_HOME=folder, XDG_CACHE_HOME=f"{work}/cache",
               DOLPHIN_POGUE_DATA=f"{folder}/data", DOLPHIN_POGUE_SCRIPT=f"{folder}/script", **more)
    return subprocess.Popen([program, "launch", f"{discs}/lan/{game}/game.iso", "--windowed", *options], env=env,
                            stdout=open(f"{folder}/out", "w"), stderr=open(f"{folder}/err", "w"))


def log(name):
    try:
        with open(f"{work}/{name}/data/log.txt", errors="replace") as file: return file.read()
    except FileNotFoundError: return ""


def heard(name):
    """Frames that came whole, and not, and how many whole ones from which copies"""
    said = re.findall(r"network: (\d+) good, (\d+) wrong, from((?: \d+:\d+)*)", log(name))
    if not said: return 0, 0, {}
    return int(said[-1][0]), int(said[-1][1]), {int(a): int(b) for a, b in (each.split(":") for each in said[-1][2].split())}


def all_hear(copies, frames):
    """Whether each of them, a name and its number, got that many from each of the others"""
    return all(heard(name)[2].get(other, 0) >= frames for name, number in copies.items() for other in copies.values() if other != number)


def until(true, seconds):
    end = time.time() + seconds
    while not true():
        if time.time() > end: return False
        time.sleep(0.1)
    return True


def ports():
    with open("/proc/net/udp") as file: used = {int(line.split()[1].split(":")[1], 16) for line in file.readlines()[1:]}
    return used & set(range(47700, 47708))


copies = {}
copies["quiet"] = start("quiet", "1", "--set", "lan=off")
check(until(lambda: "network: none" in log("quiet"), 60), "no adapter with lan=off")
check(not ports(), f"no port with lan=off: {ports()}")
copies["quiet"].terminate()
copies["one"] = start("one", "1")
copies["other"] = start("other", "other")
check(until(lambda: len(ports()) == 2, 60), f"each has a port of its own: {ports()}")
stranger = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
stranger.bind(("127.0.0.1", 0))
# On a port that greetings go to it also hears them: so many copies that aren't there greet that no place is left, and then it says a real
# one's greeting as if it were its own. And it passes on what each says to it to the others, also when that one is gone
thief = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
thief.bind(("127.0.0.1", 47707))
thief.setblocking(False)
greetings, passed_on, answers = {}, {}, 0


def steal():
    global answers
    try:
        while True:
            data, at = thief.recvfrom(4096)
            if len(data) == 51 and data[4] == 1:
                greetings[at[1]] = data
                if any(data[29:37]):  # with a word: to the thief itself
                    answers += 1
                    passed_on[at[1], data] = data
    except BlockingIOError: pass
    for (whose, _), data in passed_on.items():
        for to in greetings:
            if whose != to: thief.sendto(data, ("127.0.0.1", to))
    for to in greetings:
        for whose, data in greetings.items():
            if whose == to: continue
            for _ in range(20): thief.sendto(data[:5] + random.randbytes(8) + data[13:], ("127.0.0.1", to))
            thief.sendto(data, ("127.0.0.1", to))


check(until(lambda: steal() or len(greetings) == 2, 30), "greetings go to every port")
copies["two"] = start("two", "2")
copies["three"] = start("three", "3")
players = {"one": 1, "two": 2, "three": 3}
random.seed(5)
magic = struct.pack("<I", 0x324E4C47)
end = time.time() + 150
while time.time() < end and not all_hear(players, 100):
    steal()
    for port in range(47700, 47704):
        for data in (b"", b"\0", magic, magic + b"\2", magic + b"\1" + bytes(24), magic + b"\1" + bytes(40), magic + b"\2" + bytes(24) + random.randbytes(1500), magic + b"\3" + bytes(24),
                     random.randbytes(random.randrange(2000)), magic + bytes([random.randrange(5)]) + random.randbytes(random.randrange(1600))):
            stranger.sendto(data, ("127.0.0.1", port))
    time.sleep(0.02)
for name, number in players.items():
    good, wrong, others = heard(name)
    check(wrong == 0, f"{name}: {wrong} frames were spoilt")
    check(others.keys() == set(players.values()) - {number} and min(others.values()) >= 100, f"{name}: frames from each: {others}")
    check("found 127.0.0.1" in log(name), f"{name}: found the others")
    # (the menu was opened: the others don't wait for it)
    check("playing with other consoles" in log(name), f"{name}: knows that it is playing")
    check(log(name).count("lan: found") == 2, f"{name}: believed only the others: {re.findall('lan: .*', log(name))}")
check(answers > 10, f"the thief was asked for its word: {answers}")
check(heard("other")[0] == 0, f"another game hears nothing: {heard('other')}")
before = heard("two")[0]
copies["one"].terminate()
check(until(lambda: copies["one"].poll() is not None, 15) and copies["one"].poll() == 0, "one leaves")
check(until(lambda: re.search(r"lan: .* left", log("two")), 10), "the others are told")
check(until(lambda: heard("two")[0] > before + 100, 30), "and go on")
until(lambda: steal() or any("127.0.0.1:47707" in log(name) for name in players), 6)
for name in players: check("127.0.0.1:47707" not in log(name), f"{name}: believed what somebody passed on")
thief.close()
copies["again"] = start("again", "1")
before = {name: heard(name)[2].get(1, 0) for name in ("two", "three")}
check(until(lambda: all_hear({"again": 1, "two": 2}, 50) and all_hear({"again": 1, "three": 3}, 50) and
            all(heard(name)[2].get(1, 0) >= before[name] + 50 for name in before), 60), f"one that comes later plays with both: {[heard(name)[2] for name in (*before, "again")]}")
# one is stopped for longer than the others wait for it, and goes on
copies["again"].send_signal(signal.SIGSTOP)
check(until(lambda: "nothing more from" in log("two"), 60), "the others go on without one that is stopped")
found = log("two").count("lan: found"), heard("again")[0]
copies["again"].send_signal(signal.SIGCONT)
check(until(lambda: log("two").count("lan: found") > found[0] and heard("again")[0] > found[1] + 100, 60), "it comes back when it goes on")
for name, copy in copies.items():
    if copy.poll() is None: copy.terminate()
until(lambda: all(copy.poll() is not None for copy in copies.values()), 15)
# started at the same moment
together = {f"together-{number}": number for number in (1, 2, 3)}
for name, number in together.items(): copies[name] = start(name, str(number))
check(until(lambda: all_hear(together, 100), 90), f"all who start at once play together: {[heard(name)[2] for name in together]}")
for name in together: copies[name].terminate()
# States that were saved with the adapter in use go on, also those of a version that kept the adapter in another way: the consoles then find
# each other. One of a version that isn't known is refused, and stays
pair = {"kept-1": 1, "kept-2": 2}
until(lambda: all(copies[name].poll() is not None for name in together), 15)
for name, number in pair.items():
    copies[name] = start(name, str(number), script="400 save 1\n")
    check(until(lambda: "state 1: saved" in log(name), 60), f"{name}: a state is saved")
    copies[name].terminate()
    until(lambda: copies[name].poll() is not None, 15)
here = os.path.dirname(os.path.abspath(__file__))
state = "data/states/GTLE01/slot1.state"
for version in 192, 193:
    for name, number in pair.items():
        new = f"{name}-{version}"
        os.makedirs(os.path.dirname(f"{work}/{new}/{state}"))
        made = subprocess.run([sys.executable, "-I", f"{here}/old_state.py", f"{work}/{name}/{state}", f"{work}/{new}/{state}", str(version)], capture_output=True, text=True)
        check(made.returncode == 0, f"{new}: {made.stderr}")
        copies[new] = start(new, str(number), "--state", "1")
    again = {f"{name}-{version}": number for name, number in pair.items()}
    check(until(lambda: all_hear(again, 100), 60), f"states of version {version} go on together: {[heard(name)[2] for name in again]}")
    for name in again:
        check(heard(name)[1] == 0 and "a broken page" not in log(name), f"{name}: {heard(name)[1]} frames were spoilt")
        check("test: started" not in log(name), f"{name}: goes on in the middle")
        copies[name].terminate()
    until(lambda: all(copies[name].poll() is not None for name in again), 15)
for version in 191, 194:
    name = f"kept-{version}"
    os.makedirs(os.path.dirname(f"{work}/{name}/{state}"))
    subprocess.run([sys.executable, "-I", f"{here}/old_state.py", f"{work}/kept-1/{state}", f"{work}/{name}/{state}", str(version)])
    with open(f"{work}/{name}/{state}", "rb") as file: whole = file.read()
    copies[name] = start(name, "1", script="60 load 1\n240 quit\n")
    check(until(lambda: copies[name].poll() is not None, 60) and copies[name].poll() == 0, f"{name}: the game goes on: {copies[name].poll()}")
    check("error state 1: not loaded" in log(name), f"{name}: refused")
    with open(f"{work}/{name}/{state}", "rb") as file: check(file.read() == whole, f"{name}: the state stays")
for name, copy in copies.items():
    check(until(lambda: copy.poll() is not None, 15) and copy.poll() == 0, f"{name}: ends with {copy.poll()}")
    if copy.poll() is None: copy.kill()
    check("core alert" not in log(name), f"{name}: the core complains")
    check("error" not in log(name).replace("core error", "") or name in ("kept-191", "kept-194"), f"{name}: " + next((l for l in log(name).split("\n") if l.startswith("error")), "an error"))
print(passed, failed)
