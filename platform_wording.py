"""Reversible display-text substitutions in the supported game's message table."""
TABLE, STRIDE, RECORDS = 0x1072F2, 255, 227
# Specific phrases run before the general console-name substitution.
# A record of -1 applies to every record in that language.
TEXT_REPLACEMENTS = (
    (0, -1, b'Xbox hard disk', b'Nintendo Switch SD card'),
    (0, -1, b"Please don't turn\noff your Xbox console.", b"Please don't\nturn off your Nintendo Switch."),
    (1, -1, b'le disque dur de la Xbox', b'la carte SD Nintendo Switch'),
    (3, -1, b'el disco de memoria de la Xbox', b'la tarjeta SD Nintendo Switch'),
    (4, 162, b'disco rigido Xbox', b'scheda SD Nintendo Switch'),
    (4, 163, b'disco Xbox', b'scheda SD Nintendo Switch'),
    (5, -1, b'vaste schijf\nvan de Xbox', b'SD-kaart\nvan de Nintendo Switch'),
)


def platform_wording(data, reverse=False):
    result = bytearray(data)
    changed = 0
    for language in range(6):
        for record in range(RECORDS):
            offset = TABLE + (language * RECORDS + record) * STRIDE
            text = bytes(result[offset:offset + STRIDE]).split(b'\0', 1)[0]
            needle = b'Nintendo Switch' if reverse else b'Xbox'
            if needle not in text:
                continue
            for lang, rec, before, after in TEXT_REPLACEMENTS:
                if language == lang and rec in (-1, record):
                    text = text.replace(after, before) if reverse else text.replace(before, after)
            text = text.replace(b'Nintendo Switch', b'Xbox') if reverse else text.replace(b'Xbox', b'Nintendo Switch')
            if len(text) >= STRIDE:
                raise ValueError('Nintendo Switch message exceeds its reserved space.')
            result[offset:offset + STRIDE] = text.ljust(STRIDE, b'\0')
            changed += 1
    if changed != 29:
        raise ValueError('Unexpected console-message revision.')
    return bytes(result)
