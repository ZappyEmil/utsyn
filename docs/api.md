# API

Plain HTTP on your own network. The token is on the settings page (hold KEY for two seconds). There is no HTTPS: treat the token as something anyone on the same network could learn.

## `POST /api/note`

`Authorization: Bearer TOKEN`

| Field | | |
| --- | --- | --- |
| `text` | up to 120 characters | About 28 fit on the line. An empty text removes the note |
| `detail` | up to 160 | The smaller second line |
| `id` | default `note` | A new note with the same id replaces the old one |
| `minutes` | default 60, at most 10080 | How long it stays |
| `priority` | 0–100, default 60 | See below |

The bottom line shows the highest priority. Below 20 nothing is shown. For comparison: rain on the way is 36–70, a train you are about to miss 76–90, a red weather warning 95. A person can always dismiss a note with BOOT.

Twelve notes are kept. They are gone after a restart.

## `GET /api/screen.bmp`

`Authorization: Bearer TOKEN`. What is on the panel right now, 400 × 300, 1 bit.

## `GET /api/status`

No token. Version, connection and address.

## Home Assistant

`secrets.yaml`

```yaml
utsyn_auth: "Bearer TOKEN"
```

`configuration.yaml`

```yaml
rest_command:
  utsyn:
    url: "http://DISPLAY/api/note"
    method: post
    headers:
      authorization: !secret utsyn_auth
    content_type: "application/json"
    payload: '{{ {"id": id, "text": text | default(""), "detail": detail | default(""), "minutes": minutes | default(60), "priority": priority | default(60)} | to_json }}'
```

An automation:

```yaml
- alias: "Washing machine on the display"
  triggers:
    - trigger: numeric_state
      entity_id: sensor.washing_machine_power
      below: 5
      for: "00:03:00"
  actions:
    - action: rest_command.utsyn
      data: { id: laundry, text: "The laundry is done", minutes: 90 }
```

Give the display a fixed address in your router.

## USB console

With the cable in, any serial terminal works: `shot`, `status`, `scan`, `key`, `boot`, `hold`, `demo 0`–`demo 8`, `demo off`, `restart`. `tools/device.py` wraps them and saves screenshots as PNG.
