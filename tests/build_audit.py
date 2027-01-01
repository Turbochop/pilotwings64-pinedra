"""Build a separate MiSTer instrument, using objects from a completed build.py run."""
from pathlib import Path
import argparse
import subprocess

tests = Path(__file__).resolve().parent
parser = argparse.ArgumentParser()
parser.add_argument("--tree", type=Path, default=tests.parent)
parser.add_argument("--cc", required=True)
parser.add_argument("--include", required=True)
parser.add_argument("--libs", type=Path, required=True)
args = parser.parse_args()
tree = args.tree.resolve()
local = tree / "local"
src = (tree / "native.c").read_text()
qa = (tree / "qa.h").read_text()


def patch(old, new):
    global src
    if src.count(old) != 1:
        raise ValueError("Check probe site " + old)
    src = src.replace(old, new)


# Preserve the regular retry fixture. Extend just the number of iterations
# on this instrument. Keep the original map exit and re-entry at the end.
for old, new in [("visits>=3", "visits>=11"), ("visits==3", "visits==11"),
                 ("visits>=4", "visits>=12"), ("retries_with_cue==2", "retries_with_cue==10")]:
    assert qa.count(old) == 1, old
    qa = qa.replace(old, new)
patch('#include "qa.h"', qa + '\n#include "probe.h"')
if 'static int present_flight(' in src:
    src = "#define PW64_DEMO_FADE_TEST 1\n" + src
    # Allow exact triangle-by-triangle comparisons against older probes.
    patch("if(half_rate||!flight_can_pace(", "if(profile_all||half_rate||!flight_can_pace(")
    patch("if(argc<3)return 2;", 'profile_all=getenv("PW64_PROFILE_ALL")!=NULL; if(argc<3)return 2;')
    patch("int previous=last;", "entered=now(); int previous=last;")
    patch("else{render_frame(dl);pnd_gl_swap();}",
          "else{submitted=now();render_frame(dl);swapping=now();pnd_gl_swap();capture(entered,now(),last);}")
    patch("if(flight_skip(&flight_clock,now()))scene_opacity(dl,count);",
          "if(flight_skip(&flight_clock,now())){if(frame>=1900)exit(78);omitted[frame]=1;scene_opacity(dl,count);}")
    draw_gate = "if(!keep_menu&&!flight){"
else:
    patch("int previous=last;", "double entered=now(); int previous=last;")
    draw_gate = "if(!keep_menu){"
patch(draw_gate + "\n   render_frame(dl);",
      draw_gate + "\n   submitted=now(); render_frame(dl);")
patch("pnd_gl_swap();\n  }\n  if(black_since", "swapping=now();pnd_gl_swap(); capture(entered,now(),state);\n  }\n  if(black_since")
patch("if(++frame==limit)", "observe(state); if(++frame==limit)")
patch("void level_reset(void){", "void level_reset(void){ arena(level_next,1);")
patch("level_next=p+size;", "level_next=p+size;arena(level_next,0);")
patch("if(argc<3)return 2;", "if(argc<3)return 2;\n if(!strcmp(argv[2],\"unit\"))return unit();")
if "screen_height()" in src:
    patch("pnd_gl_swap_interval(1);", r"""pnd_gl_swap_interval(1);
  {
   GLint samples=-1,viewport[4]={0};
   glGetIntegerv(GL_SAMPLES,&samples);
   glGetIntegerv(GL_VIEWPORT,viewport);
   printf("MSAA enabled %d samples %d\n",glIsEnabled(GL_MULTISAMPLE),samples);
   printf("Viewport %d %d %d %d\n",viewport[0],viewport[1],viewport[2],viewport[3]);
  }""")
patch("if(argc!=3)return 2;", "if(argc!=3)return 2;\n auto_keys=1;")
patch("if(!limit&&!retry_test&&(polled", "if(!auto_keys&&!limit&&!retry_test&&(polled")
patch('f=fopen("pilot-full.eep","rb");', 'f=NULL;')
patch('static void save_game(void){', 'static int fixture_mode;\nstatic void save_game(void){')
patch('if(limit)return;\n FILE *f=fopen', 'if(fixture_mode!=1)return;\n FILE *f=fopen')
src = src.replace("pilot-full.eep", "fixture.eep")
patch('limit=atoi(argv[2]);auto_keys=argc>3;', 'limit=atoi(argv[2]);auto_keys=argc>3; if(argc==4)fixture_init(argv[3]);')
patch('if(++frame==limit){', 'if(++frame==limit){if(flight)exit(77);')
patch('limit=atoi(argv[2]);', 'flight=argc==4&&!strcmp(argv[3],"flight");limit=atoi(argv[2]);')
patch(" indirect(V_appEntrypoint);", ' if(!strcmp(argv[2],"rings"))return rings();\n indirect(V_appEntrypoint);')
patch("}else if(limit<=0)return 2;", '}else if(!strcmp(argv[2],"rings"))limit=1;else if(limit<=0)return 2;')
probe = local / "probe.c"
probe.write_text(src)
objects = sorted(local.glob("part*.o")) + [local / "dispatch.o"]
assert len(objects) == 25 and all(p.exists() for p in objects)
subprocess.run([args.cc, "-std=gnu11", "-ffp-contract=off", "-fno-strict-aliasing",
                "-mcpu=cortex-a9", "-mfloat-abi=hard", "-mfpu=neon", "-O2", "-pthread",
                "-I" + str(tree), "-I" + str(tests), "-I" + args.include,
                "-DCOUNT_EXCHANGE=" + str(int("write_count(" in src)), probe, *objects,
                args.libs / "libGL.so.1", args.libs / "libSDL2-2.0.so.0", "-lm",
                "-o", local / "probe"], check=True)
