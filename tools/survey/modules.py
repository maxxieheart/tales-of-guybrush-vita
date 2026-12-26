"""Engine module map of the iPad build: functions and code bytes per source file, grouped by area.
  python -I tools/survey/modules.py exe/ios-ch1-1.1 > out/survey/modules.tsv      (file, area, funcs, bytes)
  python -I tools/survey/modules.py exe/ios-ch1-1.1 --areas                      (per-area totals)
Sizes: distance to the next function symbol (approximate: includes literal pools / padding)."""
import bisect, collections, os, re, sys

AREAS = [  # (area, regex on the file name) - first match wins
    ('lua_vm', r'^GameEngine/lua/'), ('third_party', r'(curl|yajl|zlib|speex|md5|ThirdParty)'),
    ('render_gl', r'Platforms/GL/'), ('platform_ios', r'(Platforms/(iPhone|Apple)|iPhone_Game)'),
    ('script_api', r'/Lua[A-Z]\w*\.cpp$'), ('script_core', r'/(ScriptManager|ScriptObject|LuaReference)'),
    ('meta', r'/(Meta|PropertySet|PropTree|PropertyKey|ObjCache|Handle|HandleObjectInfo)'),
    ('resource_io', r'/(Resource|DataStream|Archive|TTArchive|FileName|Blowfish|ResourceConcrete|Compress)'),
    ('animation', r'/(Anim|Animation|Skeleton|Keyframed|Compressed|Procedural|InverseKinematics|SkeletonPose|Pose|Mixer|PlaybackController)'),
    ('chore', r'/Chore'), ('dialog', r'/(Dlg|Dialog|Lang|Language|Localiz|Subtitle|Text|Font)'),
    ('scene_agent', r'/(Scene|Agent|Actor|Acting|Camera|Light|Rollover|Selectable|Cursor|Input|WalkBox|Path|Walk|Physics|Trigger)'),
    ('render', r'/(Render|T3|D3D|Mesh|Texture|Shader|Bitmap|Particle|Effect)'),
    ('audio', r'/(Sound|Audio|Voice|FMOD|Music)'),
    ('save_engine', r'/(Save|Load|Engine|Game|Prefs|Thread|Memory|Heap|Timer|Time|Log|Debug|Console)'),
]

def area(f):
    for a, r in AREAS:
        if re.search(r, f): return a
    return 'other'

def main(d, areas_only):
    addrs = {}
    for l in open(os.path.join(d, 'MonkeyIsland101_symbols.tsv'), encoding='utf-8'):
        a, t, n = l.rstrip('\n').split('\t', 2)
        if t in 'tT': addrs[int(a, 16)] = n
    srt = sorted(addrs)
    per = collections.defaultdict(lambda: [0, 0])
    for l in open(os.path.join(d, 'function_sources.tsv'), encoding='utf-8'):
        a, f, n = l.rstrip('\n').split('\t', 2)
        a = int(a, 16); f = f.replace('/TelltaleLocal/T3/Trunk/Engine/', '')
        i = bisect.bisect_right(srt, a)
        size = (srt[i] - a) if i < len(srt) else 0
        per[f][0] += 1; per[f][1] += size
    if areas_only:
        tot = collections.defaultdict(lambda: [0, 0, 0])
        for f, (n, b) in per.items():
            t = tot[area(f)]; t[0] += 1; t[1] += n; t[2] += b
        print('area\tfiles\tfuncs\tbytes')
        for a, (fl, n, b) in sorted(tot.items(), key=lambda x: -x[1][2]): print('%s\t%d\t%d\t%d' % (a, fl, n, b))
    else:
        print('file\tarea\tfuncs\tbytes')
        for f, (n, b) in sorted(per.items()): print('%s\t%s\t%d\t%d' % (f, area(f), n, b))

if __name__ == '__main__':
    main(sys.argv[1], '--areas' in sys.argv)
