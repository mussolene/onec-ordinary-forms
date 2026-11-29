#!/usr/bin/env python3
"""Внутренний вход нативного стенда: именованный XML в типизированные вызовы.

Это не формат хранения формы и не замена Form.xml. Неподдержанные понятия
отклоняются до запуска платформы. Исходный Form.bin здесь не читается.
"""
import argparse
import pathlib
import struct
import math
import uuid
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
    scalar_codecs = {'boolean': 'b', 'integer': 'i', 'integer32': 'i',
                     'string': 's', 'localized-text': 's', 'localized-string': 's',
                     'decimal': 'n'}

    # Реквизиты задаются общим авторским IForm, до создания контролов.
    attribute_nodes = root.findall('Attributes')
    main_nodes = root.findall('MainAttribute')
    if len(attribute_nodes) > 1 or len(main_nodes) > 1:
        raise ValueError('Повторная коллекция реквизитов или основной реквизит')
    attribute_records = []
    attribute_ids, attribute_names = set(), set()
    type_names = {'boolean': 'Boolean', 'string': 'String', 'numeric': 'Number',
                  'date': 'Date', 'binary': 'BinaryData', 'type': 'Type',
                  'valueList': 'ValueList', 'valueTable': 'ValueTable',
                  'valueTree': 'ValueTree'}

    def unsigned(text, maximum=2**31 - 1):
        value = int(text)
        if not 0 <= value <= maximum:
            raise ValueError('Число реквизита вне диапазона')
        return value

    def boolean(text):
        if text not in ('true', 'false'):
            raise ValueError('Некорректный признак реквизита')
        return text == 'true'

    def type_domain_entries(domain):
        if domain.attrib or (domain.text or '').strip():
            raise ValueError('Некорректный TypeDomain')
        entries, seen_types = [], set()
        for entry in domain:
            if (entry.tag != 'Entry' or len(entry) or (entry.text or '').strip() or
                    (entry.tail or '').strip()):
                raise ValueError('Некорректный тип реквизита')
            term = entry.get('term')
            known = term in type_names
            allowed = {'term'}
            if term in ('string', 'binary'):
                allowed |= {'length', 'variable'}
            elif term == 'numeric':
                allowed |= {'length', 'precision', 'nonNegative'}
            elif term == 'date':
                allowed |= {'date', 'time'}
            elif term in ('object', 'reference', 'list', 'unknown'):
                allowed |= {'typeUuid', 'typeName'}
            if set(entry.attrib) - allowed or not (known or entry.get('typeUuid')):
                raise ValueError('Не поддержано описание типа реквизита')
            guid = uuid.UUID(entry.get('typeUuid')).bytes_le if entry.get('typeUuid') else None
            native_name = type_names.get(term, entry.get('typeName', ''))
            key = guid if guid is not None else native_name
            if key in seen_types:
                raise ValueError('Повторный тип реквизита')
            seen_types.add(key)
            qualifier, length, precision, flags = 0, 0, 0, 0
            if term in ('string', 'binary'):
                qualifier = 1 if term == 'string' else 4
                length = unsigned(entry.get('length', '0'))
                flags = boolean(entry.get('variable', 'true'))
            elif term == 'numeric':
                qualifier = 2
                length = unsigned(entry.get('length', '0'), 64)
                precision = unsigned(entry.get('precision', '0'), length)
                flags = boolean(entry.get('nonNegative', 'false'))
            elif term == 'date':
                qualifier = 3
                flags = (1 if boolean(entry.get('date', 'false')) else 0) | (2 if boolean(entry.get('time', 'false')) else 0)
            entries.append((native_name, guid, qualifier, length, precision, flags))
        if len(entries) > 100000:
            raise ValueError('Слишком много типов реквизита')
        return entries

    for collection in attribute_nodes:
        if collection.attrib or (collection.text or '').strip() or (collection.tail or '').strip():
            raise ValueError('Некорректная коллекция Attributes')
        for attribute in collection:
            if (attribute.tag != 'Attribute' or set(attribute.attrib) != {'id', 'name'} or
                    (attribute.tail or '').strip()):
                raise ValueError('Некорректный реквизит')
            identity = unsigned(attribute.get('id'))
            name = attribute.get('name')
            if identity in attribute_ids or not name.isidentifier() or name.casefold() in attribute_names:
                raise ValueError('Повторный ID или некорректное имя реквизита')
            attribute_ids.add(identity)
            attribute_names.add(name.casefold())
            fields = {field.tag: field for field in attribute}
            if (len(fields) != len(attribute) or set(fields) - {'TypeDomain', 'Main', 'StoredData'} or
                    'TypeDomain' not in fields or (attribute.text or '').strip() or
                    any((field.tail or '').strip() for field in attribute)):
                raise ValueError('Не поддержано описание реквизита')
            options = []
            for key in ('Main', 'StoredData'):
                node = fields.get(key)
                if node is not None and (node.attrib or len(node)):
                    raise ValueError('Некорректный признак реквизита')
                options.append(boolean(node.text or '') if node is not None else False)
            entries = type_domain_entries(fields['TypeDomain'])
            attribute_records.append((identity, name, options, entries))
    attribute_name_by_id = {identity: name for identity, name, _, _ in attribute_records}
    main_identity = 0
    if main_nodes:
        main = main_nodes[0]
        if (set(main.attrib) != {'attributeId'} or len(main) or
                (main.text or '').strip() or (main.tail or '').strip()):
            raise ValueError('Некорректный MainAttribute')
        main_identity = unsigned(main.get('attributeId'))
        if main_identity not in attribute_ids:
            raise ValueError('Основной реквизит не объявлен')
    if len(attribute_records) > 100000:
        raise ValueError('Слишком много реквизитов')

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
        enums = set()
        localized = set()
        authoring_defaults = {}
        aliases = {}
        events = {e.get('name'): e.get('apiName') or e.get('name')
                  for e in descriptor.iter('Event')} if descriptor is not None else {}
        if descriptor is not None:
            for prop in descriptor.iter('Property'):
                kind = scalar_codecs.get(prop.get('valueCodec'))
                key = prop.get('name')
                authoring_id = prop.get('authoringId')
                if obj is root.find('Panel'):
                    authoring_id = None
                aliases[key] = '@Author:' + authoring_id if authoring_id is not None else (prop.get('apiName') or key)
                if kind:
                    names[key] = kind
                if prop.get('valueCodec') == 'enumeration':
                    enums.add(key)
                if prop.get('valueCodec') in ('localized-text', 'localized-string'):
                    localized.add(key)
                if authoring_id is not None and obj.tag == 'Panel':
                    if not kind or prop.get('authoringDefault') is None:
                        raise ValueError(f'У авторского свойства Panel отсутствует тип или умолчание: {key}')
                    authoring_defaults[key] = (kind, prop.get('authoringDefault'))
        values = []
        seen = set()
        for node in obj:
            if node.tag == 'Events':
                if node.attrib or node.tag in seen or (node.text or '').strip():
                    raise ValueError('Некорректная коллекция Events')
                seen.add(node.tag)
                event_names = set()
                for event in node:
                    if (event.tag not in events or event.tag in event_names or
                            set(event.attrib) - {'id'} or (event.tail or '').strip()):
                        raise ValueError(f'Не поддержано событие: {event.tag}')
                    event_names.add(event.tag)
                    if len(event):
                        if (len(event) != 1 or event[0].tag != 'Action' or
                                set(event[0].attrib) != {'name'} or len(event[0]) or
                                (event[0].text or '').strip() or
                                (event[0].tail or '').strip() or
                                (event.text or '').strip()):
                            raise ValueError(f'Не поддержано действие события: {event.tag}')
                        handler = event[0].get('name')
                    else:
                        handler = (event.text or '').strip()
                    if handler:
                        if not handler.isidentifier():
                            raise ValueError(f'Некорректное имя обработчика: {event.tag}')
                        values.append(('@Event:' + events[event.tag], 'o', ('Action', [('s', handler)])))
                    else:
                        values.append(('@Event:' + events[event.tag], 'u', ''))
                continue
            if obj is root.find('Panel') and node.tag in ('Position', 'Width', 'Height', 'Left', 'Top'):
                raise ValueError('Геометрия главной Panel не поддержана нативным входом')
            if obj is root and node.tag in ('ChildItems', 'Panel', 'Attributes', 'MainAttribute'):
                continue
            if obj.tag == 'Panel' and node.tag == 'ChildItems':
                continue
            if node.tag == 'Position' and node.attrib:
                raise ValueError('Не поддержаны атрибуты Position')
            nodes = list(node) if node.tag == 'Position' else [node]
            for value in nodes:
                if value.tag == 'DataPath' and obj is not root:
                    if (set(value.attrib) != {'attributeId'} or len(value) or
                            (value.text or '').strip() or value.tag in seen):
                        raise ValueError('Не поддержана вложенная привязка DataPath')
                    identity = unsigned(value.get('attributeId'))
                    binding = attribute_name_by_id.get(identity)
                    if binding is None:
                        raise ValueError('Реквизит привязки DataPath не объявлен')
                    seen.add(value.tag)
                    values.append(('Data', 's', binding))
                    continue
                if value.tag == 'ValueType' and obj is not root:
                    if value.tag in seen:
                        raise ValueError('Повторное описание типа значения')
                    seen.add(value.tag)
                    values.append(('ValueType', 't', type_domain_entries(value)))
                    continue
                if value.tag in enums and set(value.attrib) == {'type', 'member'} and not len(value):
                    if (value.tag in seen or not value.get('type') or
                            not value.get('member') or (value.text or '').strip()):
                        raise ValueError(f'Некорректное перечисление: {value.tag}')
                    seen.add(value.tag)
                    values.append((aliases.get(value.tag, value.tag), 'e',
                                   (value.get('type'), value.get('member'))))
                    continue
                if (value.tag in localized and not value.attrib and not (value.text or '').strip() and
                        len(value) == 1 and value[0].tag == 'DefaultText' and not value[0].attrib and
                        not len(value[0]) and not (value[0].tail or '').strip()):
                    if value.tag in seen:
                        raise ValueError(f'Повторное свойство: {value.tag}')
                    seen.add(value.tag)
                    values.append((aliases.get(value.tag, value.tag), 's', value[0].text or ''))
                    continue
                if value.attrib and not len(value):
                    if value.tag in seen:
                        raise ValueError(f'Повторное свойство: {value.tag}')
                    kind, recipe = compound(value)
                    seen.add(value.tag)
                    values.append((aliases.get(value.tag, value.tag), kind, recipe))
                    continue
                if len(value) or value.attrib or value.tag not in names:
                    raise ValueError(f'Не поддержано нативным стендом: {value.tag}')
                if value.tag in seen:
                    raise ValueError(f'Повторное свойство: {value.tag}')
                seen.add(value.tag)
                kind, text = names[value.tag], value.text or ''
                if value.tag == 'TypeLinkItem' and obj.find('TypeLink') is None and int(text) != 1:
                    raise ValueError('TypeLinkItem без TypeLink должен иметь значение 1')
                if kind == 'b' and text not in ('true', 'false'):
                    raise ValueError(f'Некорректное булево значение: {value.tag}')
                if kind == 'i':
                    number = int(text)
                    if not -(2**31) <= number < 2**31:
                        raise ValueError(f'Число вне диапазона: {value.tag}')
                    text = str(number)
                values.append((aliases.get(value.tag, value.tag), kind, text))
        values.extend((aliases[key], kind, default) for key, (kind, default) in authoring_defaults.items() if key not in seen)
        return values

    records = [('', '', '', None, properties(root, palette.find('.//Palette/Form')))]
    panels = root.findall('Panel')
    if panels and panels[0].attrib:
        raise ValueError('Не поддержаны атрибуты главной Panel')
    if len(panels) > 1:
        raise ValueError('Главная Panel должна быть единственной')
    records.append(('@Panel', '', '', None, properties(panels[0], controls.get('Panel')) if panels else []))
    names = set()

    def page_values(page, owner_id):
        fields = {node.tag: node for node in page}
        if (set(page.attrib) != {'name'} or len(fields) != len(page) or 'Position' not in fields or
                set(fields) - {'Title', 'Visible', 'Enabled', 'Position', 'ChildItems'}):
            raise ValueError('Не поддержана структура Page')
        title = fields.get('Title')
        caption = ''
        if title is not None:
            if (title.attrib or (title.text or '').strip() or len(title) > 1 or
                    (len(title) and (title[0].tag != 'DefaultText' or title[0].attrib or len(title[0])))):
                raise ValueError('Не поддержана локализация заголовка Page')
            if len(title):
                caption = title[0].text or ''

        position = fields['Position']
        coordinates = {node.tag: node for node in position}
        edges = ('Left', 'Top', 'Width', 'Height')
        if (position.attrib or len(coordinates) != len(position) or
                set(coordinates) != {*edges, 'Bindings'}):
            raise ValueError('Page должна содержать прямоугольник и привязки границ')
        anchors = {}
        bindings = coordinates['Bindings']
        if bindings.attrib:
            raise ValueError('Не поддержаны атрибуты привязок Page')
        for anchor in bindings:
            edge = anchor.get('coordinate')
            if (anchor.tag != 'AnchorBinding' or edge not in ('right', 'bottom') or edge in anchors or
                    anchor.get('targetCoordinate') != edge or anchor.get('targetId') != owner_id or
                    set(anchor.attrib) - {'coordinate', 'targetCoordinate', 'targetId', 'offset'} or
                    len(anchor) or (anchor.text or '').strip()):
                raise ValueError('Привязка Page должна указывать на одноимённую границу владельца')
            anchors[edge] = str(int(anchor.get('offset', '0')))
        if len(anchors) != 2:
            raise ValueError('Page должна содержать правую и нижнюю привязки')
        result = [('Caption', 's', caption)]
        for flag in ('Visible', 'Enabled'):
            node = fields.get(flag)
            value = 'true' if node is None else node.text
            if node is not None and (node.attrib or len(node) or value not in ('true', 'false')):
                raise ValueError('Некорректный флаг Page')
            result.append((flag, 'b', value))
        for edge in edges:
            node = coordinates[edge]
            if node.attrib or len(node):
                raise ValueError('Некорректная координата Page')
            result.append(('@' + edge, 'i', str(int(node.text))))
        return result + [('@RightOffset', 'i', anchors['right']), ('@BottomOffset', 'i', anchors['bottom'])]

    def append_children(obj, owner='', owner_id=None, page_index=None, depth=0):
        children = obj.findall('ChildItems')
        if depth > 64 or len(children) > 1:
            raise ValueError('Некорректная иерархия ChildItems')
        if not children:
            return
        collection = children[0]
        if any(child.tag == 'Page' for child in collection):
            if page_index is not None or any(child.tag != 'Page' for child in collection):
                raise ValueError('Страницы должны непосредственно принадлежать форме или панели')
            for index, page in enumerate(collection):
                values = page_values(page, owner_id)
                records.append(('@Page', page.get('name', ''), owner, index, values))
                append_children(page, owner, owner_id, index, depth + 1)
            return
        for child in collection:
            if set(child.attrib) - {'id', 'name'}:
                raise ValueError('Не поддержаны атрибуты контрола')
            descriptor = controls.get(child.tag)
            name = child.get('name', '')
            if descriptor is None or not name or name.casefold() in names:
                raise ValueError(f'Некорректный тип или имя контрола: {child.tag}')
            names.add(name.casefold())
            records.append((descriptor.get('apiName'), name, owner, page_index, properties(child, descriptor)))
            if child.tag == 'Panel':
                append_children(child, name, child.get('id'), depth=depth + 1)

    append_children(root)
    if len(records) > 100000:
        raise ValueError('Слишком много объектов')
    data = bytearray(struct.pack('<III', len(attribute_records), bool(main_nodes), main_identity))

    def append_text(text):
        encoded = text.encode('utf-16-le')
        if len(encoded) > 100000 or '\0' in text:
            raise ValueError('Недопустимая строка')
        data.extend(struct.pack('<I', len(encoded)))
        data.extend(encoded)

    def append_type_entries(entries):
        data.extend(struct.pack('<I', len(entries)))
        for native_name, guid, qualifier, length, precision, flags in entries:
            append_text(native_name)
            data.extend(struct.pack('<I', guid is not None))
            if guid is not None:
                data.extend(guid)
            data.extend(struct.pack('<IIII', qualifier, length, precision, flags))

    def append_value(kind, value, depth=0):
        if depth > 32:
            raise ValueError('Слишком глубокое значение')
        append_text(kind)
        if kind == 't':
            append_text('')
            append_type_entries(value)
        elif kind in ('o', 'e'):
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

    for identity, name, options, entries in attribute_records:
        data.extend(struct.pack('<I', identity))
        append_text(name)
        data.extend(struct.pack('<II', *options))
        append_type_entries(entries)
    data.extend(struct.pack('<I', len(records)))

    for typ, name, owner, page_index, values in records:
        append_text(typ)
        append_text(name)
        append_text(owner)
        data.extend(struct.pack('<I', 0 if page_index is None else page_index + 1))
        data.extend(struct.pack('<I', len(values)))
        for key, kind, value in values:
            append_text(key)
            append_value(kind, value)
    pathlib.Path(output).write_bytes(data)
    return {'objects': len(records), 'controls': len(names),
            'attributes': len(attribute_records), 'main_attribute': bool(main_nodes),
            'properties': sum(len(record[-1]) for record in records)}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source')
    parser.add_argument('output')
    args = parser.parse_args()
    try:
        print(compile_commands(args.source, args.output))
    except (ValueError, KeyError, ET.ParseError) as exc:
        parser.exit(2, f'{exc}\n')
