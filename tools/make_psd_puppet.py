#!/usr/bin/env python3
"""Draws a small character as a PSD the puppet import takes (Editor/PsdPuppet.h). Needs psd-tools, pillow and numpy.

    make_psd_puppet.py <out.psd> [plain|changed|<broken case>]

`plain`: body (root) with head, an arm of two joints and eyes with three drawings. `changed`: the head moved and
renamed, a fourth drawing, the lower arm gone. The broken cases are refused: text in their name says why.
"""
import sys

from PIL import Image, ImageDraw
from psd_tools import PSDImage
from psd_tools.constants import BlendMode, Tag

W, H = 400, 500


def shape(kind, box, colour):
    picture = Image.new('RGBA', (box[2] - box[0], box[3] - box[1]), (0, 0, 0, 0))
    draw = ImageDraw.Draw(picture)
    size = (0, 0, picture.width - 1, picture.height - 1)
    (draw.ellipse if kind == 'oval' else draw.rectangle)(size, fill=colour)
    return picture, box[0], box[1]


class Maker:
    def __init__(self):
        self.document = PSDImage.new('RGBA', (W, H))
        self.next = 2

    def number(self, layer):
        layer.tagged_blocks.set_data(Tag.LAYER_ID, self.next)
        self.next += 1
        return layer

    def group(self, parent, name, number=None):
        made = self.document.create_group(name=name)
        if parent is not None:
            parent.append(made)
        if number:
            made.tagged_blocks.set_data(Tag.LAYER_ID, number)
        else:
            self.number(made)
        return made

    def paint(self, parent, name, kind, box, colour, number=None):
        picture, left, top = shape(kind, box, colour)
        made = self.document.create_pixel_layer(picture, name=name, top=top, left=left)
        parent.append(made)
        if number:
            made.tagged_blocks.set_data(Tag.LAYER_ID, number)
        else:
            self.number(made)
        return made


def make(case):
    m = Maker()
    up = 20 if case == 'changed' else 0
    # later ones lie above
    rig = m.group(None, 'Rig', 100)
    body = m.group(rig, 'Body', 101)
    arm = m.group(body, 'Arm', 110)
    if case != 'changed':
        hand = m.group(arm, 'Hand', 111)
        m.paint(hand, 'paint', 'oval', (60, 330, 110, 380), (230, 190, 160, 255), 112)
    m.paint(arm, 'paint', 'box', (70, 230, 100, 345), (60, 90, 180, 255), 113)
    m.paint(arm, 'Joint', 'oval', (78, 232, 92, 246), (255, 0, 0, 255), 114)
    m.paint(body, 'shirt', 'box', (90, 220, 250, 420), (70, 110, 210, 255), 102)
    stripe = m.paint(body, 'stripe', 'box', (90, 300, 250, 330), (255, 255, 255, 255), 103)
    stripe.opacity = 128
    m.paint(body, 'joint root', 'oval', (160, 400, 180, 420), (255, 0, 0, 255), 104)
    head = m.group(body, 'Skull' if case == 'changed' else 'Head', 120)
    m.paint(head, 'face', 'oval', (100, 80 - up, 240, 235 - up), (235, 195, 165, 255), 121)
    eyes = m.group(head, 'Eyes', 130)
    drawings = m.group(eyes, 'Appearances', 131)
    m.paint(drawings, 'closed', 'box', (130, 146 - up, 210, 154 - up), (40, 30, 30, 255), 132)
    m.paint(drawings, 'wide', 'oval', (128, 130 - up, 212, 168 - up), (250, 250, 250, 255), 133)
    m.paint(drawings, 'open', 'oval', (130, 138 - up, 210, 162 - up), (90, 160, 90, 255), 134)
    if case == 'changed':
        m.paint(drawings, 'angry', 'box', (130, 140 - up, 210, 160 - up), (200, 40, 40, 255), 135)
    if case == 'blend':
        stripe.blend_mode = BlendMode.MULTIPLY
    elif case == 'split':
        m.paint(body, 'collar', 'box', (120, 215, 220, 230), (20, 20, 90, 255))
    elif case == 'marker':
        m.paint(drawings, 'joint', 'oval', (130, 138, 210, 162), (90, 160, 90, 255))
    elif case == 'empty':
        m.paint(drawings, 'nothing', 'box', (130, 138, 210, 162), (0, 0, 0, 0))
    elif case == 'ids':
        stripe.tagged_blocks.set_data(Tag.LAYER_ID, 121)
        drawings.tagged_blocks.set_data(Tag.LAYER_ID, 121)
    elif case == 'second':
        m.group(None, 'rig')
    elif case == 'norig':
        rig.name = 'Puppet'
    return m.document


if __name__ == '__main__':
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    make(sys.argv[2] if len(sys.argv) > 2 else 'plain').save(sys.argv[1])
