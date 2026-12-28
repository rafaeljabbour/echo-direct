"""Home Assistant's MCP server as the tests pretend it: what it says of the use of its tools, its only prompt, and what it tells when nothing matches.  The words are copied from its source
(home-assistant/core, homeassistant/components/homeassistant/llm.py and components/intent/llm.py, helpers/intent.py), of 2026.12.3 and of 2026.8.0, the last one that names its tools without the integration
they are of ("HassTurnOn"; since 2026.9 "intent__HassTurnOn").  Asked over MCP it does not know which device asks, so it knows no area and no timers of it."""

LIVE = {True: ('You ARE equipped to answer questions about the current state of\n'
               'the home by retrieving live context. This is a primary function. Do not state you lack the\n'
               'functionality if the question requires live data.\n'
               'If the user asks about device existence/type (e.g., "Do I have lights in the bedroom?"): Answer\n'
               'from the static context below.\n'
               'If the user asks about the CURRENT state, value, or mode (e.g., "Is the lock locked?",\n'
               '"Is the fan on?", "What mode is the thermostat in?", "What is the temperature outside?"):\n'
               '    1.  Recognize this requires live data.\n'
               '    2.  You MUST use the provided tool to retrieve live context. This tool will provide the needed real-time information (like temperature from the local weather, lock status, etc.).\n'
               "    3.  Use the tool's response to answer the user accurately, stating the actual value or state it returned.\n"
               'For general knowledge questions not about the home: Answer truthfully from internal knowledge.\n'),
        False: ('You ARE equipped to answer questions about the current state of\n'
                'the home using the `GetLiveContext` tool. This is a primary function. Do not state you lack the\n'
                'functionality if the question requires live data.\n'
                'If the user asks about device existence/type (e.g., "Do I have lights in the bedroom?"): Answer\n'
                'from the static context below.\n'
                'If the user asks about the CURRENT state, value, or mode (e.g., "Is the lock locked?",\n'
                '"Is the fan on?", "What mode is the thermostat in?", "What is the temperature outside?"):\n'
                '    1.  Recognize this requires live data.\n'
                '    2.  You MUST call `GetLiveContext`. This tool will provide the needed real-time information (like temperature from the local weather, lock status, etc.).\n'
                '    3.  Use the tool\'s response** to answer the user accurately (e.g., "The temperature outside is [value from tool].").\n'
                'For general knowledge questions not about the home: Answer truthfully from internal knowledge.\n')}
USE = ('When controlling Home Assistant always call the intent tools. Use {}HassTurnOn to lock and {}HassTurnOff to unlock a lock. When controlling a device, prefer passing just name and domain. When controlling an area, prefer passing just area name and domain.')
AREA = "When a user asks to turn on all devices of a specific type, ask the user to specify an area, unless there is only one device of that type."
TIMERS = "This device is not able to start timers."
NAME = "Device control"
OF = {"GetLiveContext": "homeassistant__"}                  # whose tool it is; any other: intent__


def called(name, new=True):
    """what the tool NAME is called: by 2026.9 and later, or before"""
    return (OF.get(name, "intent__") if new else "") + name


def prompt(devices, new=True):
    """all of it, for DEVICES: (name, area, domain)"""
    listed = "".join(f"- names: {n}\n  domain: {kind}\n  areas: {area}\n" for n, area, kind in sorted(devices))
    return "\n".join([LIVE[new], "Static Context: An overview of the areas and the devices in this smart home:", listed, USE.replace("{}", "intent__" if new else ""), AREA, TIMERS])


def asked(method, params, devices, new=True):
    """the result for prompts/list and prompts/get, None: another method"""
    about = f"Default prompt for Home Assistant {NAME} API"
    if method == "prompts/list": return {"prompts": [{"name": NAME, "description": about}]}
    if method == "prompts/get" and params["name"] == NAME: return {"description": about, "messages": [{"role": "assistant", "content": {"type": "text", "text": prompt(devices, new)}}]}


def unmatched(devices, name=None, area=None, domains=()):
    """why nothing of DEVICES is meant by these, as intent.py async_match_targets finds it out and MatchFailedError says it"""
    same = lambda a, b: a.casefold().strip() == b.casefold(); left = [d for d in devices if not domains or d[2] in domains]
    why = ("No entities matched the domain" if not left else "No entities matched the name" if name and not any(same(name, d[0]) for d in left) else "The area does not exist" if area and not any(same(area, d[1]) for d in devices) else "No entities were in the area")
    given = [f"{k} {v!r}" for k, v in (("name", name), ("area", area)) if v] + ([f"domains {', '.join(sorted(domains))}"] if domains else [])
    return f"Error calling tool: {why} (given {', '.join(given)})"
