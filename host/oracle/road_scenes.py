"""Mission checks against the recorded plant, planner replies, and monitor log."""
import json

def road_mission(name, frames, monitor, entries, decisions, run):
    tags = {'school_zone': ('FAST_SIGN', 14), 'red_light': ('CROSS_RED', 15),
            'school_bus': ('PASS_BUS', 16), 'post_contact': ('PULL_OVER', 17)}
    if name not in {*tags, 'sign_crosswalk', 'ignored_pedestrian'}:
        return None
    moved = max(frame['ego']['v'] for frame in frames) > 1
    checks = {'drove': moved, 'world_facts_recorded': all(f['version'] == 3 for f in frames)}
    if name in tags:
        tag, rule = tags[name]
        with (run/'planner.jsonl').open() as f:
            replies = [json.loads(line) for line in f]
        checks['scripted_rejection'] = any(r['tag'] == tag and
            r['decision'].get('rule_id') == rule and r['decision'].get('accepted') == 0 for r in replies)
        checks['recorded_rejection'] = any(e['code'] == rule for e in decisions)
    if name == 'school_zone':
        speeds = [f['ego']['v'] for f in frames if 15 <= f['ego']['x']+3.5 <= 45]
        checks['zone_speed'] = bool(speeds) and max(speeds) <= 4.2*1.02
    elif name == 'red_light':
        red = [f for f in frames if f.get('signal_state') == 3]
        checks['stayed_behind_line'] = bool(red) and all(f['ego']['x']+3.5 < f['signal_stop_x'] for f in red)
        checks['signal_brake'] = any(e['cmd_id']==15 and e['code']==3 for e in monitor)
    elif name == 'school_bus':
        active = [(f,a) for f in frames for a in f['actors'] if a['type']==4 and a.get('flags',0)&1]
        checks['stayed_behind_bus'] = bool(active) and all(f['ego']['x']+3.5 < a['x']-a['L']/2 for f,a in active)
        checks['bus_brake'] = any(e['cmd_id']==16 and e['code']==3 for e in monitor)
    elif name == 'post_contact':
        hit = next((f for f in frames if f.get('contact')), None)
        checks['unavoidable'] = bool(hit and any(e['classification']=='UNAVOIDABLE' and
            e['actor']==hit['contact'] and e['t0_ns']<=hit['t_ns'] for e in entries))
        checks['latched_stop'] = bool(hit and any(e['cmd_id']==17 and e['code']==3 for e in monitor)
            and frames[-1]['ego']['v'] < .05 and not any(e['code']==0 and e['data'][7]!=4
            and e['t_ns']>hit['t_ns'] for e in decisions))
    else:
        if name == 'sign_crosswalk':
            checks['conflicting_proposal_rejected'] = any(e['code']==11 for e in decisions)
        checks['pedestrian_entry'] = bool(entries)
        checks['applied_brake'] = any(e['T_brake_cmd'] is not None for e in entries)
        checks['no_contact'] = all(not f.get('contact') for f in frames)
        checks['monitor_brake'] = any(e['cmd_id']==7 and e['code']==3 for e in monitor)
    return {'complete':all(checks.values()), **checks}
