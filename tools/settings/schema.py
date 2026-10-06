"""Shared schema validator. Does not import Qt or load product libraries."""


def validate_schema(doc):
    if not isinstance(doc, dict) or doc.get('version') != 1 or not isinstance(doc.get('items'), list):
        raise ValueError('unsupported schema')
    if len(doc['items']) > 4096:
        raise ValueError('schema too large')
    digest = doc.get('source_sha256')
    if digest is not None and (not isinstance(digest, str) or len(digest) != 64 or
                               any(x not in '0123456789abcdef' for x in digest)):
        raise ValueError('invalid source hash')
    identities = set()
    for item in doc['items']:
        if not isinstance(item, dict):
            raise ValueError('invalid schema item')
        for name in ('id', 'section', 'key'):
            value = item.get(name)
            if not isinstance(value, str) or not value or len(value.encode('utf-16-be')) > 2048 or '\0' in value:
                raise ValueError('invalid schema text')
        if item['id'] in identities:
            raise ValueError('duplicate schema identity')
        identities.add(item['id'])
        if type(item.get('codec')) is not int or not 0 <= item['codec'] <= 10 or not isinstance(item.get('enum'), list):
            raise ValueError('invalid codec/enum')
        values, labels = set(), set()
        if len(item['enum']) > 6:
            raise ValueError('too many enum choices')
        for choice in item['enum']:
            if (not isinstance(choice, dict) or type(choice.get('value')) is not int or
                    not -2147483648 <= choice['value'] <= 2147483647 or
                    not isinstance(choice.get('label'), str) or '\0' in choice['label'] or
                    len(choice['label'].encode('utf-16-be')) > 2048):
                raise ValueError('invalid enum choice')
            if choice['value'] in values or choice['label'] in labels:
                raise ValueError('duplicate enum choice')
            values.add(choice['value']); labels.add(choice['label'])
    if 'pages' in doc:
        if not isinstance(doc['pages'], list):
            raise ValueError('invalid schema pages')
        for page in doc['pages']:
            if not isinstance(page, dict) or not isinstance(page.get('id'), str) or not isinstance(page.get('widgets'), list):
                raise ValueError('invalid schema page')
            for expected, widget in enumerate(page['widgets']):
                if not isinstance(widget, dict) or type(widget.get('row')) is not int or widget['row'] != expected:
                    raise ValueError('invalid page row')
                if type(widget.get('parent')) is not int or widget['parent'] > widget['row']:
                    raise ValueError('invalid page parent')
                if any(type(widget.get(key)) is not int for key in ('widget_class', 'control_id', 'radio_group', 'flags')):
                    raise ValueError('invalid page widget integer')
                if not isinstance(widget.get('label'), str):
                    raise ValueError('invalid page widget label')
    return doc
