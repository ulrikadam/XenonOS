"""Reads the XenonOS log sent over the Ethernet cable, and sends it commands.

    python scripts/netlog.py                 listen until Ctrl+C
    python scripts/netlog.py --seconds 30    listen for 30 seconds
    python scripts/netlog.py PING            send a command, show the answers
    python scripts/netlog.py TEXTE           the text currently on the screen
    python scripts/netlog.py "MANETTE 0002"  press pad buttons (0002 = down)
    python scripts/netlog.py USB             what each USB device says it is

The console broadcasts UDP datagrams on port 3600 and listens on port 3601.
Nothing leaves this PC except the command you type, sent as a broadcast on
each local network interface. Standard library only.

A datagram can be lost on the way. Since M15 a command is sent with a number
("#n COMMAND") and repeated until the console answers "RECU n"; the console
carries out a given number only once, so a repeat never presses a button
twice (since M83 it keeps the last sixteen numbers: with only the last one,
a copy still waiting in a busy console was carried out again after a newer
command). Copies are sent later and later (ATTEMPT_WAITS), so that fewer pile
up. --simple sends the bare command once, as before M15.
"""
import argparse
import os
import socket
import sys
import time

LOG_PORT, COMMAND_PORT = 3600, 3601
ATTEMPT_WAITS = (0.6, 1.0, 1.5, 2.0, 2.5, 3.0)    # Seconds before each copy is sent again (M83).
ATTEMPTS, ATTEMPT_SECONDS = len(ATTEMPT_WAITS), ATTEMPT_WAITS[0]
SEQUENCES, REORDER_SECONDS = 100000, 0.4


def new_number():
    """A command number from 1 to 99999999 that differs from one run to the next."""
    return int.from_bytes(os.urandom(4), "big") % 99999999 + 1


def acknowledges(line, number):
    """True when a log line is the console's receipt for command `number`."""
    words = line.split()
    return len(words) >= 2 and words[0] == "RECU" and words[1] == str(number)


def local_addresses():
    """IPv4 addresses of this PC, one per interface, without duplicates."""
    found = []
    try:
        for info in socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET):
            if info[4][0] not in found:
                found.append(info[4][0])
    except OSError:
        pass
    return [a for a in found if not a.startswith("127.")]


def listener():
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    sock.bind(("", LOG_PORT))
    sock.settimeout(0.5)
    return sock


def send(command):
    """Broadcasts the command on every interface: the cable to the console
    is usually not the PC's main network."""
    sent = 0
    for address in local_addresses() or [""]:
        try:
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as out:
                out.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
                out.bind((address, 0))
                out.sendto(command.encode("ascii"), ("255.255.255.255", COMMAND_PORT))
                sent += 1
        except OSError as error:
            print("# envoi impossible depuis %s : %s" % (address or "*", error), file=sys.stderr)
    return sent


def main():
    parser = argparse.ArgumentParser(description="Journal et commandes XenonOS par Ethernet")
    parser.add_argument("command", nargs="?", help="PING, TEXTE, INFO, SON, USB, ou \"MANETTE hhhh [ms]\"")
    parser.add_argument("--simple", action="store_true",
                        help="envoyer la commande une seule fois, sans numero (noyaux d'avant M15)")
    parser.add_argument("--seconds", type=float, help="duree d'ecoute (defaut : 3 s apres une commande, sinon sans fin)")
    parser.add_argument("--all", action="store_true", help="montrer aussi les lignes VIVANT")
    parser.add_argument("--output", help="ajouter aussi les lignes a ce fichier")
    args = parser.parse_args()

    sock = listener()
    log = open(args.output, "a", encoding="ascii", errors="replace") if args.output else None
    number, attempts, next_attempt, confirmed = 0, 0, None, False
    if args.command and args.simple:
        print("# commande envoyee sur %d interface(s), sans numero" % send(args.command))
    elif args.command:
        number, next_attempt = new_number(), time.monotonic()
        sock.settimeout(0.1)
    duration = args.seconds if args.seconds is not None else (3.0 if args.command else None)
    deadline = time.monotonic() + duration if duration is not None else None
    received = 0
    recent = {}                         # Sequence text -> (line, when): copies seen lately.
    held = {}                           # Sequence number -> (line, sender, when), waiting for its turn.
    expected = None                     # Next sequence number to show.
    sock.settimeout(0.1)

    def show(sequence, line, sender):
        nonlocal confirmed, next_attempt, deadline
        if number and acknowledges(line, number):
            if not confirmed:
                print("# commande %d recue par la console (envoi %d)" % (number, attempts))
                confirmed, next_attempt = True, None
                if duration is not None:            # The answers follow the receipt.
                    deadline = time.monotonic() + duration
            return
        if line.startswith("VIVANT ") and not args.all:
            return
        stamp = time.strftime("%H:%M:%S")
        print("%s %s  %s" % (stamp, sender, line), flush=True)
        if log:
            log.write("%s %05d %s\n" % (stamp, sequence, line))
            log.flush()

    def release(force=False):
        """Shows the held lines in order. A line that has waited REORDER_SECONDS
        for earlier ones is shown anyway, with a note about the gap."""
        nonlocal expected
        while held:
            if expected in held:
                line, sender, _ = held.pop(expected)
                show(expected, line, sender)
                expected = (expected + 1) % SEQUENCES
                continue
            if not force and time.monotonic() - min(item[2] for item in held.values()) < REORDER_SECONDS:
                break
            following = min(held, key=lambda s: (s - expected) % SEQUENCES)
            print("# lignes manquantes entre %05d et %05d" % ((expected - 1) % SEQUENCES, following))
            expected = following

    try:
        while deadline is None or time.monotonic() < deadline or next_attempt is not None:
            if next_attempt is not None and time.monotonic() >= next_attempt:
                if attempts == ATTEMPTS:
                    print("# AUCUN ACCUSE DE RECEPTION apres %d envois : commande peut-etre non executee" % attempts)
                    next_attempt = None
                    continue
                attempts += 1
                send("#%d %s" % (number, args.command))
                next_attempt = time.monotonic() + ATTEMPT_WAITS[attempts - 1]
            try:
                data, sender = sock.recvfrom(2048)
            except socket.timeout:
                release()
                continue
            text = data.decode("ascii", errors="replace")
            if not text.startswith("XO "):
                continue                            # Not from XenonOS.
            sequence, _, line = text[3:].partition(" ")
            if not sequence.isdigit():
                continue
            # Since M17 each line comes twice (straight to this PC, and as a
            # broadcast), on two paths that do not keep the same order: the
            # second copy is dropped, and lines are put back in order.
            now = time.monotonic()
            previous = recent.get(sequence)
            if previous and previous[0] == line and now - previous[1] < 2.0:
                continue
            recent[sequence] = (line, now)
            if len(recent) > 400:
                recent = {k: v for k, v in recent.items() if now - v[1] < 2.0}
            received += 1
            value = int(sequence) % SEQUENCES
            behind = expected is not None and (expected - value) % SEQUENCES
            if expected is None:
                expected = value
            elif 0 < behind <= 64:                  # Its gap was already reported: show it late.
                show(value, line, sender[0])
                continue
            elif behind and behind < SEQUENCES // 2:    # The console restarted its numbering.
                release(force=True)
                expected = value
            held[value] = (line, sender[0], now)
            release()
        release(force=True)
    except KeyboardInterrupt:
        release(force=True)
    print("# %d ligne(s) recue(s)" % received)
    if number and not confirmed:
        return 2
    return 0 if received else 1


if __name__ == "__main__":
    sys.exit(main())
