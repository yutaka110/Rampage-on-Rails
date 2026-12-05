"""Exercise the compact local cue, real interception and early lock teaching.

Skips preceding course waves and drives aim/hold/release through the native
input path. The first-defense stages include an off-target start, reaction
delay and an aim sweep. All lock and collision results come from gameplay.
"""
from pathlib import Path
import argparse
import csv
import hashlib
import json
import math
import os
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
LABELS = ['aim', 'hold-one-lock', 'release-two-locks', 'lasers-in-flight',
          'interception-success', 'counter-hit', 'second-heavy-normal-speed', 'miss-retry', 'early-lock-guide',
          'first-heavy-charge', 'gatling-spin-start', 'gatling-spin-ready', 'heavy-armor-start', 'heavy-armor-open', 'heavy-hit-settle',
          'gatling-cart-energy', 'heavy-cart-energy', 'first-gatling-cue',
          'first-heavy-cue', 'first-heavy-release', 'first-defense-success',
          'gatling-counter-open', 'heavy-counter-open', 'gatling-counter-hit',
          'gatling-late-counter-hit', 'heavy-late-counter-hit']
COUNTER_DURATION = (2.10, 3.00)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--stages', type=int, nargs='+', choices=range(len(LABELS)), default=list(range(len(LABELS))))
    parser.add_argument('--output', type=Path, default=ROOT / 'generated/heavy-intercept-review')
    parser.add_argument('--exe', type=Path, default=ROOT / 'generated/attack-warning/Release/GE3.exe')
    args = parser.parse_args()
    out = args.output.resolve()
    work = out / 'native'
    work.mkdir(parents=True, exist_ok=True)
    shutil.copytree(ROOT / 'Resources', work / 'Resources', dirs_exist_ok=True)
    exe = args.exe.resolve()
    shutil.copy2(exe, work / 'GE3.exe')
    for name in ['dxcompiler.dll', 'dxil.dll']:
        runtime = exe.with_name(name)
        if runtime.is_file():
            shutil.copy2(runtime, work / name)
    original_course = (ROOT / 'Resources/courses/ShortCompleteRun.course').read_text(encoding='utf-8-sig')
    boss_lines = []
    intro_lines = []
    for line in original_course.splitlines():
        p = line.split('|')
        if not (p[0] == 'wave' and p[1] != 'short_lock') and not (p[0] in ('enemy_placement', 'encounter_beat') and p[4] != 'short_lock') and not (p[0] == 'event' and p[2] == 'enemy_wave'):
            intro_lines.append(line)
        if p[0] == 'wave' and p[1] != 'short-mothership':
            continue
        if p[0] in ('enemy_placement', 'encounter_beat') and p[4] != 'short-mothership':
            continue
        if p[0] == 'event' and p[2] == 'enemy_wave':
            continue
        boss_lines.append(line)
    build = hashlib.sha256((work / 'GE3.exe').read_bytes()).hexdigest()
    manifest = out / 'native-verification.json'
    previous = json.loads(manifest.read_text()) if manifest.exists() else []
    evidence = {item['stage']: item for item in previous if item.get('build_sha256') == build}
    for stage in args.stages:
        label = LABELS[stage]
        (work / 'Resources/courses/ShortCompleteRun.course').write_text('\n'.join(intro_lines if stage == 8 else boss_lines) + '\n', encoding='utf-8')
        env = os.environ.copy()
        for key in list(env):
            if key.startswith(('GE3_POST_BOSS_', 'GE3_ENERGY_SHIELD_', 'GE3_KILL_BOOST_', 'GE3_SPEED_FEEL_')):
                env.pop(key)
        env.update(GE3_SUNFALL_PREVIEW_DISTANCE='390' if stage == 8 else '3290', GE3_SUNFALL_PREVIEW_FREEZE='0',
                   GE3_HEAVY_TUTORIAL_AUDIT='1', GE3_HEAVY_TUTORIAL_CAPTURE_STAGE=str(stage),
                   GE3_FIRST_DEFENSE_AUDIT=str(int(stage >= 17)),
                   GE3_HEAVY_TUTORIAL_AUDIT_MISS=str(int(stage in (7,14,16))),
                   GE3_CARRIER_WEAPON_REVIEW=str(int(10<=stage<=13)),
                   GE3_CART_DAMAGE_AUDIT=str(int(stage in (7,14))),
                   GE3_CART_ENERGY_AUDIT=str(int(stage in (15,16))),
                   GE3_COURSE_FRAME_EXPORT=str(out / f'{label}.png'), GE3_COURSE_FRAME_EXPORT_FRAMES='1')
        if stage == 8:
            # Complete the ordinary weapon step through real input before
            # reviewing the replacement staged lock guide.
            env.update(GE3_BASIC_TUTORIAL_AUDIT='1', GE3_BASIC_TUTORIAL_CAPTURE_STAGE='2')
        result = subprocess.run([str(work / 'GE3.exe')], cwd=work, env=env, timeout=120)
        log = work / 'logs/heavy_tutorial_audit.csv'
        shutil.copy2(log, out / f'{label}-telemetry.csv')
        rows = list(csv.DictReader(log.open()))
        last = rows[-1]
        assert result.returncode == 0 and (out / f'{label}.png').exists(), (label, last)
        assert float(last['hp']) > 0, last
        if stage < 4:
            assert last['learned'] == '0' and last['focus_part'] == '1', last
        if stage in (17,18):
            assert int(last['focus_part']) == stage-17 and float(last['focus_weight']) > .95, last
            assert last['aim_progress'] == last['primary_held'] == last['lock_held'] == '0', last
        if stage == 19:
            assert last['step'] == '3' and last['locks'] == '2' and last['learned'] == '0', last
        if stage == 20:
            gatling = [r for r in rows if r['focus_part'] == '0']
            heavy = [r for r in rows if r['focus_part'] == '1']
            assert gatling and heavy
            for focus, fire, limit in [(gatling,'rapid_fires',2.20), (heavy,'heavy_fires',2.80)]:
                assert {r[fire] for r in focus} == {'1'}
                assert .98 < float(focus[-1]['focus_age']) <= limit, focus[-1]
                assert .27 < min(float(r['scale']) for r in focus if float(r['age']) == 0 or r['learned'] == '0') < .29
                assert .07 < float(focus[0]['camera_fov']) - min(float(r['camera_fov']) for r in focus) < .10
            primary = next(r for r in rows if r['focus_part']=='0' and r['primary_held']=='1')
            lock = next(r for r in rows if r['focus_part']=='1' and r['lock_held']=='1')
            assert float(primary['focus_age']) >= .98 and float(lock['age']) >= .98
            assert int(last['gatling_intercepts']) == 24, 'Gatling defense must intercept the whole burst'
            assert any(r['counter_part']=='0' and float(r['counter'])>=COUNTER_DURATION[0]-.01 for r in rows)
            assert any(r['step']=='4' and r['locks']=='2' for r in rows)
            assert last['learned']=='1' and last['counter_part']=='1' and float(last['scale'])==1, last
            assert float(last['hp']) == float(rows[0]['hp']), last
        if stage in (21,22,23,24,25):
            part = int(stage in (22,25))
            assert last['counter_part'] == str(part), last
            assert int(last['gatling_intercepts']) == 24 and float(last['hp']) == float(rows[0]['hp']), last
        if stage in (21,22):
            duration = COUNTER_DURATION[part]
            assert any(abs(float(r['counter']) - duration) < .001 and r['counter_part'] == str(part) for r in rows)
            assert .13 <= duration - float(last['counter']) <= .24, last
            assert float(last['counter_damage']) == 0, last
            if stage == 22:
                assert last['learned'] == '1' and last['locks'] == '2', last
        if stage in (23,24,25):
            assert float(last['counter_damage']) > 0, last
        if stage in (23,24):
            assert float(last['counter']) > 0, last
        if stage in (24,25):
            before = 1.15 if stage == 24 else 1.80
            key = 'primary_held' if stage == 24 else 'lock_held'
            opened = next(i for i, r in enumerate(rows) if r['counter_part'] == str(part) and
                          abs(float(r['counter']) - COUNTER_DURATION[part]) < .001)
            started_index = next(i for i, r in enumerate(rows) if i > opened and r['counter_part'] == str(part)
                                 and float(r['counter']) > 0 and r[key] == '1')
            started = rows[started_index]
            assert COUNTER_DURATION[part] - float(started['counter']) > before, started
            if stage == 25:
                released = next(r for r in rows[started_index+1:] if r['lock_held'] == '0')
                assert float(released['counter']) > 0 and int(released['frame']) < int(last['frame']), released
        if stage == 1:
            assert last['locks'] == '1', last
        if stage in (2, 3):
            assert last['locks'] == '2', last
        if stage in (4, 5, 6):
            assert last['learned'] == '1', last
            assert any(r['step'] == '4' for r in rows), 'success must follow travelling lasers'
            success = next(r for r in rows if r['step'] == '5')
            assert abs(float(success['counter']) - COUNTER_DURATION[1]) < .01, success
            assert float(success['age']) == 0, success
        if stage == 5:
            assert float(last['counter_damage']) > 0 and float(last['scale']) == 1, last
        if stage == 6:
            assert last['heavy_fires'] == '2' and float(last['scale']) == 1 and last['step'] == '5', last
            assert last['focus_part'] == '-1' and last['focus_weight'] == '0', last
            follow_up = [r for r in rows if r['heavy_fires'] == '2' and 1 <= int(r['step']) <= 4]
            held = next(r for r in follow_up if r['lock_held'] == '1')
            assert float(held['age']) >= .48, held
            assert all(r['scale'] == '1' and r['focus_part'] == '-1' for r in follow_up)
            assert any(r['step'] == '4' and r['locks'] == '2' for r in follow_up)
            assert float(last['hp']) == float(rows[0]['hp']), last
            assert any(r['heavy_fires']=='1' and r['heavy_charging']=='1' for r in rows)
            assert all(r['first_heavy_charge']=='0' for r in rows if r['heavy_fires']!='0')
        if stage in (7,14):
            assert last['learned'] == '0' and float(last['scale']) == 1 and last['step'] == '7', last
            cart=out / f'{label}-damage.csv'
            shutil.copy2(work / 'logs/cart_damage_feel.csv',cart)
            with cart.open() as stream:
                reactions=list(csv.DictReader(stream))
            heavy=[r for r in reactions if r['hit']=='heavy']
            assert len(heavy)==1 and heavy[0]['audio']=='1' and int(heavy[0]['particles'])>0, heavy
            if stage==14:
                assert min(float(r['heave']) for r in reactions if int(r['frame'])>=int(heavy[0]['frame']))<-.06, reactions[-4:]
        if stage == 9:
            assert last['first_heavy_charge']=='1' and last['heavy_fires']=='0' and float(last['scale'])==1, last
        if stage in (15,16):
            energy=out / f'{label}-energy.csv'
            shutil.copy2(work / 'logs/cart_impact_energy.csv',energy)
            with energy.open() as stream:
                pulses=list(csv.DictReader(stream))
            source='enemy_mothership_rapid' if stage==15 else 'enemy_mothership_heavy'
            samples=[row for row in pulses if row['source']==source]
            assert len(samples)>=2 and max(int(row['strokes']) for row in samples)>=(3 if stage==16 else 1), samples
        shutter_span = None
        if 10<=stage<=13:
            with (out / f'{label}.parts.csv').open() as parts:
                meshes=list(csv.DictReader(parts))
            assert sum(p['mesh']=='gatling_turret_rotor' for p in meshes)==1, label
            shutters=[tuple(float(p[axis]) for axis in ('x','y','z'))
                      for p in meshes if p['mesh']=='carrier_heavy_turret_shutter']
            assert len(shutters)==2, label
            shutter_span=math.dist(*shutters)
            prefix='rapid' if stage<12 else 'heavy'
            assert last[f'{prefix}_fires']=='0' and last[f'{prefix}_phase'] in ('2','3') and float(last['scale'])==1, last
            if stage in (10,11):
                assert float(last['rotor_speed'])>0, last
                if stage==11:
                    angles=[float(row['rotor_angle']) for row in rows if row['rapid_fires']=='0' and row['rapid_phase'] in ('2','3')]
                    assert sum(abs(math.remainder(b-a,math.tau)) for a,b in zip(angles,angles[1:]))>1, angles
            if stage==12:
                assert 0<float(last['shutter_open'])<.55, last
            if stage==13:
                assert float(last['shutter_open'])>.95, last
                if 'heavy-armor-start' in evidence:
                    assert shutter_span>1.18*evidence['heavy-armor-start']['shutter_span'], shutter_span
        evidence[label] = dict(stage=label, build_sha256=build, last=last,
                               real_defense_seconds=sum(float(r['real_dt']) for r in rows if 1 <= int(r['step']) <= 4))
        if shutter_span is not None:
            evidence[label]['shutter_span']=shutter_span
        manifest.write_text(json.dumps(list(evidence.values()), indent=2), encoding='utf-8')
        print(json.dumps(evidence[label]), flush=True)


if __name__ == '__main__':
    main()
