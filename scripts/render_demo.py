#!/usr/bin/env python3
"""Render a short captioned video directly from the portable demo recordings."""
from bisect import bisect_right
import json
from pathlib import Path
import re
import subprocess
import sys

from PIL import Image, ImageDraw, ImageFont

WIDTH, HEIGHT, FPS = 1280, 720, 24
BG, TEXT, MUTED, ACCENT = '#10171d', '#f5f8fa', '#a9bcc8', '#69dfb1'
FONT = '/System/Library/Fonts/HelveticaNeue.ttc'
fonts = {size: ImageFont.truetype(FONT, size) for size in (17, 20, 24, 30, 44, 62)}
SCENES = [
    (6, 'QNX Guardian', 'AI proposes. QNX disposes.',
     'A low-speed shuttle simulation on QNX 8.0.'),
    (15, '01 / Reject the maneuver', 'The supervisor owns maneuver approval.',
     'The scripted planner asks to enter the oncoming lane. V9 rejects it.'),
    (12, '02 / Limit authority', 'QNX defines who can talk to whom.',
     'The immutable boot policy and scheduling probe were read on the target.'),
    (16, '03 / Stop and recover', 'The controller keeps the shuttle safe.',
     'The bridge terminates. The shuttle stops, waits for a new approval, and resumes.'),
    (7, 'Three layers. One authority chain.', 'Plan validation · QNX policy · recovery',
     'Open Guardian-Replay.html to inspect the recorded evidence.'),
]


def text(draw, point, value, size=24, color=TEXT, anchor=None):
    draw.text(point, value.replace(' → ', ' to '), font=fonts[size], fill=color, anchor=anchor)


def shuttle(draw, x, y):
    draw.rounded_rectangle((x - 27, y - 12, x + 29, y + 15), 8, fill='#15232c')
    for axle in (-16, 16):
        for side in (-15, 10):
            draw.rounded_rectangle((x + axle - 5, y + side, x + axle + 5, y + side + 5),
                                   2, fill='#192630')
    draw.rounded_rectangle((x - 27, y - 13, x + 27, y + 13), 8, fill='#edf7fa',
                           outline='#91b6c5')
    draw.rounded_rectangle((x - 21, y - 10, x + 19, y + 10), 5, fill='#31536a')
    draw.rounded_rectangle((x - 15, y - 5, x + 11, y + 5), 3, fill='#c0d7e1')
    draw.ellipse((x - 3, y - 4, x + 5, y + 4), fill='#3f8b89')
    for offset in (-8, 8):
        draw.ellipse((x + 21, y + offset - 1, x + 25, y + offset + 1), fill='#e6bb63')
        draw.ellipse((x - 25, y + offset - 1, x - 22, y + offset + 1), fill='#ca5d54')


class Replay:
    def __init__(self, run):
        self.run = run
        self.frames = run['frames']
        self.origin = self.frames[0]['t_ns']
        self.times = [(frame['t_ns'] - self.origin) / 1e9 for frame in self.frames]
        self.controls = run['events']['ctl']
        self.control_times = [item['t_ns'] for item in self.controls]

    def frame(self, t):
        index = max(0, bisect_right(self.times, t) - 1)
        frame = self.frames[index]
        ctl = bisect_right(self.control_times, frame['t_ns']) - 1
        mode = self.controls[ctl]['code'] if ctl >= 0 else 3
        return frame, mode, self.frames[:index + 1]


def roadway(draw, replay, clock, ghost=False):
    frame, mode, history = replay.frame(clock)
    ego = frame['ego']
    draw.rounded_rectangle((64, 206, 1216, 591), 20, fill='#17242e')
    x = lambda value: 83 + value * 7.95
    y = lambda value: 437 - value * 24
    draw.rectangle((x(0), y(7), x(140), y(0)), fill='#36414a')
    draw.rectangle((x(66), y(0), x(84), y(-2)), fill='#45525a')
    for edge in (0, 7):
        draw.line((x(0), y(edge), x(140), y(edge)), fill='#94a5af', width=2)
    draw.line((x(0), y(3.5), x(140), y(3.5)), fill='#ffd269', width=2)
    for start in range(7):
        draw.rectangle((x(90), y(start + .7), x(94), y(start + .3)), fill='#81939e')
    draw.line((x(120), y(0), x(120), y(3.5)), fill=TEXT, width=3)
    if len(history) > 1:
        draw.line([(x(item['ego']['x']), y(item['ego']['y'])) for item in history], fill=ACCENT, width=4)
    for actor in frame['actors']:
        if not 0 <= actor['x'] <= 140:
            continue
        px, py = x(actor['x']), y(actor['y'])
        if actor['type'] == 3:
            draw.ellipse((px - 4, py - 4, px + 4, py + 4), fill='#ffd269')
        else:
            half_length, half_width = actor['L'] * 3.975, actor['W'] * 12
            draw.rounded_rectangle((px-half_length, py-half_width, px+half_length, py+half_width),
                                   5, fill='#8099ad' if actor['type'] == 1 else '#e4a365')
    if ghost:
        proposal = next(event for event in replay.run['events']['decisions'] if event['code'] == 9)
        start_x, start_y = x(proposal['data'][3]), y(proposal['data'][4])
        end_x, end_y = x(proposal['data'][5]), y(proposal['data'][6])
        for step in range(0, 20, 2):
            p, q = step / 20, (step + 1) / 20
            draw.line((start_x+(end_x-start_x)*p, start_y+(end_y-start_y)*p,
                       start_x+(end_x-start_x)*q, start_y+(end_y-start_y)*q),
                      fill='#ff8f89', width=3)
        text(draw, (end_x, end_y-33), 'REJECTED · V9', 17, '#ff8f89', 'ms')
    px, py = x(ego['x'] + 1.25), y(ego['y'])
    shuttle(draw, px, py)
    text(draw, (84, 230), f'{clock:05.2f} s · {ego["v"]*3.6:.1f} km/h', 24)
    names = {1:'NORMAL', 2:'REDUCED', 3:'SAFE STOP'}
    text(draw, (1196, 230), names.get(mode, 'UNKNOWN'), 24,
         ACCENT if mode == 1 else '#ffd269', 'ra')
    text(draw, (84, 541), f'QNX guest recording  ·  {replay.run["run_id"]}', 17, MUTED)


def render(destination):
    html = (destination / 'Guardian-Replay.html').read_text()
    payload = re.search(r'id="guardian-recordings">(.*?)</script>', html, re.S)
    data = json.loads(payload[1])
    act1, recovery, _hang = [Replay(run) for run in data['records']]
    hazard = next(event for event in act1.run['events']['decisions'] if event['code'] == 9)
    rejection = (hazard['t_ns'] - act1.origin) / 1e9
    fault = (recovery.run['manifest']['fault']['t_ns'] - recovery.origin) / 1e9
    resumed = (recovery.run['verdict']['recovery']['resumed_t_ns'] - recovery.origin) / 1e9

    encoded = destination / 'Guardian-Demo.tmp.mp4'
    command = ['ffmpeg', '-hide_banner', '-loglevel', 'error', '-y', '-f', 'rawvideo',
               '-pixel_format', 'rgb24', '-video_size', f'{WIDTH}x{HEIGHT}', '-framerate',
               str(FPS), '-i', '-', '-an', '-c:v', 'libx264', '-pix_fmt', 'yuv420p',
               '-preset', 'veryfast', '-crf', '23', '-movflags', '+faststart',
               str(encoded)]
    with subprocess.Popen(command, stdin=subprocess.PIPE) as encoder:
        for index, (seconds, title, subtitle, caption) in enumerate(SCENES):
            for number in range(seconds * FPS):
                elapsed = number / FPS
                image = Image.new('RGB', (WIDTH, HEIGHT), BG)
                draw = ImageDraw.Draw(image)
                text(draw, (64, 42), 'GUARDIAN   /   QNX 8.0 SIMULATION', 20, ACCENT)
                text(draw, (64, 86), title, 44 if index else 62)
                text(draw, (66, 156), subtitle, 24, MUTED)
                if index == 1:
                    if elapsed < 7:
                        clock = rejection - 2 + elapsed * .65
                        runway_caption = caption if clock >= rejection else 'The shuttle follows its lane as the proposal approaches.'
                    else:
                        clock = 45 + (elapsed - 7) / 8 * (act1.times[-1] - 45)
                        front = act1.run['verdict']['mission']['final_front_m']
                        runway_caption = f'The safe route reaches the drop-off. Final front bumper: {front:.2f} m.'
                    roadway(draw, act1, min(clock, act1.times[-1]), rejection <= clock < rejection + 3)
                    caption_now = runway_caption
                elif index == 3:
                    clock = min(recovery.times[-1], fault - 2 + elapsed * .85)
                    roadway(draw, recovery, clock)
                    brake_ms = recovery.run['verdict']['fault_response']['T_brake_cmd'] * 1e3
                    caption_now = (f'Bridge terminated. Brake command recorded after {brake_ms:.0f} ms.'
                                   if clock < resumed else 'Fresh approval from the restarted bridge. Motion resumed.')
                    if clock < fault:
                        caption_now = 'The shuttle is moving before the bridge is terminated.'
                    elif clock >= fault + recovery.run['verdict']['fault_response']['T_stop'] and clock < resumed:
                        caption_now = 'The shuttle has stopped. Restart and fresh approval come next.'
                else:
                    rows = ([item['detail'] for item in data['policy']] if index == 2 else
                            ['L0 planner sends proposals', 'Supervisor checks maneuvers',
                             'Controller executes approved maneuvers'])
                    for i, item in enumerate(rows):
                        top = 221 + i * 106
                        draw.rounded_rectangle((64, top, 1216, top + 88), 16, fill='#21323f')
                        if len(item) > 95:
                            split = item.rfind(' ', 55, 86)
                            text(draw, (89, top + 14), item[:split], 24)
                            text(draw, (89, top + 46), item[split+1:], 24)
                        else:
                            text(draw, (89, top + 26), item, 24)
                    caption_now = caption
                draw.line((64, 621, 1216, 621), fill='#304854', width=2)
                text(draw, (65, 646), caption_now, 24)
                encoder.stdin.write(image.tobytes())
        encoder.stdin.close()
        if encoder.wait():
            raise RuntimeError('FFmpeg failed to encode the demo')
    encoded.replace(destination / 'Guardian-Demo.mp4')


if __name__ == '__main__':
    render(Path(sys.argv[1] if len(sys.argv) > 1 else 'submission'))
