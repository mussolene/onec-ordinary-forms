#!/usr/bin/env python3
"""Внутренний вход нативного стенда: именованный XML в типизированные вызовы.

Это не формат хранения формы и не замена Form.xml. Составные значения пока
отклоняются до запуска платформы. Исходный Form.bin здесь не читается.
"""
import argparse
import pathlib
import struct
import math
import xml.etree.ElementTree as ET


def compile_commands(source, output):
    root = ET.parse(source).getroot()
    if root.tag != 'Form' or not root.get('ordinaryFormVersion', '').startswith('2.'):
        raise ValueError('Требуется Form.xml версии 2.*')
    if set(root.attrib) - {'id', 'name', 'ordinaryFormVersion', 'reconstructionComplete'}:
        raise ValueError('Не поддержаны атрибуты Form')
    if root.get('reconstructionComplete') == 'false':
        raise ValueError('Неполная форма не допускается к сборке')
    palette = ET.parse(pathlib.Path(__file__).resolve().parent.parent /
                       'schemas/OrdinaryFormPalette.xsd')
    controls = {node.get('name'): node for node in palette.iter('Control')}
    scalar_names = {'Caption': 's', 'ToolTip': 's', 'Name': 's',
                    'AutoTitle': 'b', 'Enabled': 'b', 'Visible': 'b',
                    'Width': 'i', 'Height': 'i', 'Left': 'i', 'Top': 'i'}
    scalar_codecs = {'boolean': 'b', 'integer': 'i', 'string': 's'}

    def compound(node):
        attrs = node.attrib
        if node.tag == 'Font':
            allowed = {'kind', 'faceName', 'height', 'bold', 'italic', 'underline',
                       'strikeout', 'scale', 'autoCharSet'}
            if set(attrs) - allowed or attrs.get('autoCharSet', 'true') != 'true':
                raise ValueError('Не поддержаны параметры Font')
            kind = attrs.get('kind')
            if kind == 'automatic' and set(attrs) == {'kind'}:
                return 'o', ('Font', [])
            if kind != 'absolute':
                raise ValueError('Не поддержан вид Font')
            args = [('s', attrs.get('faceName', '')), ('n', attrs.get('height', '-1'))]
            args += [('b', attrs.get(key, 'false')) for key in
                     ('bold', 'italic', 'underline', 'strikeout')]
            args += [('n', attrs.get('scale', '100'))]
            return 'o', ('Font', args)
        if node.tag.endswith('Color'):
            if attrs == {'kind': 'automatic'}:
                return 'o', ('Color', [])
            if attrs.get('kind') != 'absolute' or set(attrs) - {'kind', 'red', 'green', 'blue', 'alpha'}:
                raise ValueError('Не поддержан вид Color')
            if attrs.get('alpha', '255') != '255':
                raise ValueError('Alpha не поддерживается конструктором Color')
            args = [('i', str(int(attrs[key]))) for key in ('red', 'green', 'blue')]
            if any(not 0 <= int(value) <= 255 for _, value in args):
                raise ValueError('Цветовая составляющая вне диапазона')
            return 'o', ('Color', args)
        if node.tag == 'Border':
            if attrs.get('kind') != 'absolute' or set(attrs) - {'kind', 'borderType', 'width'}:
                raise ValueError('Не поддержан вид Border')
            width = int(attrs.get('width', '1'))
            if not 0 <= width <= 5:
                raise ValueError('Толщина рамки вне диапазона')
            return 'o', ('Border', [('e', ('ControlBorderType', attrs['borderType'])), ('i', str(width))])
        raise ValueError(f'Не поддержано составное свойство: {node.tag}')

    def properties(obj, descriptor=None):
        names = dict(scalar_names)
        if descriptor is not None:
            for prop in descriptor.iter('Property'):
                kind = scalar_codecs.get(prop.get('valueCodec'))
                if kind:
                    names[prop.get('name')] = kind
        values = []
        seen = set()
        for node in obj:
            if obj is root.find('Panel') and node.tag in ('Position', 'Width', 'Height', 'Left', 'Top'):
                raise ValueError('Геометрия главной Panel не поддержана нативным входом')
            if obj is root and node.tag in ('ChildItems', 'Panel'):
                continue
            if node.tag == 'Position' and node.attrib:
                raise ValueError('Не поддержаны атрибуты Position')
            nodes = list(node) if node.tag == 'Position' else [node]
            for value in nodes:
                if value.attrib and not len(value):
                    if value.tag in seen:
                        raise ValueError(f'Повторное свойство: {value.tag}')
                    kind, recipe = compound(value)
                    seen.add(value.tag)
                    values.append((value.tag, kind, recipe))
                    continue
                if len(value) or value.attrib or value.tag not in names:
                    raise ValueError(f'Не поддержано нативным стендом: {value.tag}')
                if value.tag in seen:
                    raise ValueError(f'Повторное свойство: {value.tag}')
                seen.add(value.tag)
                kind, text = names[value.tag], value.text or ''
                if kind == 'b' and text not in ('true', 'false'):
                    raise ValueError(f'Некорректное булево значение: {value.tag}')
                if kind == 'i':
                    number = int(text)
                    if not -(2**31) <= number < 2**31:
                        raise ValueError(f'Число вне диапазона: {value.tag}')
                    text = str(number)
                values.append((value.tag, kind, text))
        return values

    records = [('', '', properties(root))]
    panels = root.findall('Panel')
    if panels and panels[0].attrib:
        raise ValueError('Не поддержаны атрибуты главной Panel')
    if len(panels) > 1:
        raise ValueError('Главная Panel должна быть единственной')
    records.append(('@Panel', '', properties(panels[0]) if panels else []))
    names = set()
    children = root.findall('ChildItems')
    if len(children) > 1:
        raise ValueError('ChildItems должен быть единственным')
    for child in children[0] if children else []:
        if set(child.attrib) - {'id', 'name'}:
            raise ValueError('Не поддержаны атрибуты контрола')
        descriptor = controls.get(child.tag)
        name = child.get('name', '')
        if descriptor is None or not name or name in names:
            raise ValueError(f'Некорректный тип или имя контрола: {child.tag}')
        names.add(name)
        records.append((descriptor.get('apiName'), name, properties(child, descriptor)))
    if len(records) > 100000:
        raise ValueError('Слишком много объектов')
    data = bytearray(struct.pack('<I', len(records)))

    def append_text(text):
        encoded = text.encode('utf-16-le')
        if len(encoded) > 100000 or '\0' in text:
            raise ValueError('Недопустимая строка')
        data.extend(struct.pack('<I', len(encoded)))
        data.extend(encoded)

    def append_value(kind, value, depth=0):
        if depth > 32:
            raise ValueError('Слишком глубокое значение')
        append_text(kind)
        if kind in ('o', 'e'):
            typ, children = value
            append_text(typ)
            if kind == 'e':
                append_text(children)
            else:
                data.extend(struct.pack('<I', len(children)))
                for child_kind, child_value in children:
                    append_value(child_kind, child_value, depth + 1)
        else:
            text = str(value)
            if kind == 'b' and text not in ('true', 'false'):
                raise ValueError('Некорректное булево значение')
            if kind == 'n' and not math.isfinite(float(text)):
                raise ValueError('Некорректное число')
            append_text(text)

    for typ, name, values in records:
        append_text(typ)
        append_text(name)
        data.extend(struct.pack('<I', len(values)))
        for key, kind, value in values:
            append_text(key)
            append_value(kind, value)
    pathlib.Path(output).write_bytes(data)
    return {'objects': len(records), 'controls': len(names),
            'properties': sum(len(record[2]) for record in records)}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source')
    parser.add_argument('output')
    args = parser.parse_args()
    try:
        print(compile_commands(args.source, args.output))
    except (ValueError, KeyError, ET.ParseError) as exc:
        parser.exit(2, f'{exc}\n')
