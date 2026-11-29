# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""Run and compare the two-processor Q2 standby leg. See s3.md."""
import argparse
from pathlib import Path
import re
import tempfile

import m4nqemu as rig


IMAGE = 'xp-halmacpi-soak-s3k'
CPUS = 2


def compare(result, notes):
    blocks = rig.blocks(result.splitlines())
    if not blocks or blocks[-1] != rig.console_block('', 0x403):
        rig.die('missing or unexpected debug console block')
    commands = blocks[:-1]
    if [b[0][3:].partition(' ')[0] for b in commands] != ['call', 'msginst', 'msginfo', 'msgsoak']:
        rig.die('missing or unexpected guest commands')
    helper, install, info, soak = commands
    if any(b[-1] != 'rc=0' for b in (helper, install, info)):
        rig.die('guest setup or msginfo failed')
    if not {'HAL: halmacpi.dll', 'Processors: 00000003', 'RESULT USABLE'}.issubset(info):
        rig.die('msginfo did not confirm usable MSI on the two-processor ACPI HAL')

    output = '\n'.join(soak)

    def reading(pattern):
        matches = re.findall(pattern, output, re.MULTILINE)
        if len(matches) != 1:
            rig.die('missing or repeated msgsoak reading: ' + pattern)
        return matches[0]

    # msgsoak labels this tally "hibernation(s)" for both sleep states.
    tries, missed = map(int, reading(
        r'^sleep: (\d+) hibernation\(s\) asked in round 2, '
        r"(\d+) of them missing the run's trials with nothing lost$"))
    events = re.findall(r'^\S+ standby events: (.*)$', notes, re.MULTILINE)
    pairs = events[0].split(', ') if len(events) == 1 else []
    if tries != missed + 1 or len(pairs) != 2 * tries or any(
            pairs[i:i + 2] != ['SUSPEND', 'WAKEUP'] for i in range(0, len(pairs), 2)):
        rig.die('expected one SUSPEND/WAKEUP pair for each of %d asks (%d missed); saw %r' % (tries, missed, events))

    before, lapic, cpu = reading(r'^round 2: vector ([0-9a-f]+)h, LAPIC ID (\d+), processor (\d+),')
    status, after, address, data = reading(
        r'^round 2: re-arm (.+?); after it vector ([0-9a-f]+)h, address ([0-9a-f]+)h, data ([0-9a-f]+)h')
    print('Before S3: vector %sh, LAPIC ID %s, processor %s' % (before, lapic, cpu))
    print('After S3: re-arm %s, vector %sh, address %sh, data %sh' % (status, after, address, data))
    sent_before, got_before, sent_after, got_after = map(int, reading(
        r'^round 2: the connection kept across 1 sleep: before it sent (\d+), delivered (\d+); '
        r'after the re-arm sent (\d+), delivered (\d+)$'))
    if not (sent_before == got_before > 0 and sent_after == got_after > 0):
        rig.die('the kept connection needs complete deliveries on both sides of S3')
    reading(r'^sleep: the system reports S1 no, S2 no, S3 yes, S4 (yes|no)$')
    print('MSI delivered: %d before S3, %d after re-arm' % (got_before, got_after))
    if (status != 'OK' or before != after or 'RESULT PASS' not in soak or soak[-1] != 'rc=0'
            or not any(l.startswith('round 2: the function after the re-arm:')
                       and l.endswith('(as the library reports)') for l in soak)):
        rig.die('the kept connection did not pass the guarded re-arm and soak checks')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', type=int, required=True, help='allocated QMP port')
    parser.add_argument('--timeout', type=int, default=600, help='guest run seconds')
    args = parser.parse_args()
    try:
        images, local = rig.config()
        parent = Path(local['local']['work']).resolve()
        parent.mkdir(parents=True, exist_ok=True)
        trial = Path(tempfile.mkdtemp(prefix='s3-', dir=parent))
        local['local']['work'] = str(trial)
        run = trial / ('%s-%d' % (IMAGE, CPUS))
        print('S3 artifacts: ' + str(run), flush=True)
        rc = rig.do_run(images, local, IMAGE, CPUS, args.port, False, args.timeout, True)
        if rc:
            rig.die('guest run failed with exit %d' % rc)
        compare(rig.read(run / 'result.txt'), rig.read(run / 'pids.txt'))
    except (rig.Fail, OSError, ValueError) as error:
        print('S3 comparison incomplete or failed: ' + str(error))
        return 1
    print('S3 comparison PASS')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
