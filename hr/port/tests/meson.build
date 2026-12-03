# The hosts of the differential tests (tests.tsv, tests_libs.tsv), built by build.py into build/port-tests.
# A project of its own, not part of the main one: the results of the tests depend on g++ and these flags, the main
# project takes clang only, and a build of the tests must not wait for (or reconfigure) the zoo build directory.
# build.py writes the rows file read here from the tables; its line kinds are described there.
project('port-tests', 'cpp', meson_version: '>= 1.3',
  default_options: ['buildtype=plain', 'warning_level=0', 'cpp_std=c++20', 'b_lundef=false', 'b_asneeded=false',
                    'b_staticpic=false', 'b_pie=false', 'b_ndebug=true'])

fs = import('fs')
root = fs.parent(fs.parent(fs.parent(meson.project_source_root())))
# (-U: what Meson defines by itself; the hosts keep their asserts)
args = ['-UNDEBUG', '-U_FILE_OFFSET_BITS', '-O2', '-Wno-invalid-offsetof', '-ffp-contract=off', '-fno-fast-math',
        '-ffunction-sections', '-fdata-sections', '-I' + root / 'hr']

# Every source is compiled once per group (the sources with the same flags). The libraries themselves are never
# built: each host links exactly the objects its row lists, in the row's order.
group_args = {}
group_sources = {}
test_rows = []
foreach row : fs.read(meson.project_build_root() + '.rows').strip().split('\n')
  col = row.split('\t')
  if col[0] == 'group'
    group_args += {col[1]: col[2].split()}
    group_sources += {col[1]: []}
  elif col[0] == 'source'
    group_sources += {col[1]: group_sources[col[1]] + [col[2]]}
  elif col[0] == 'test'
    test_rows += [col]
  endif
endforeach

groups = {}
foreach name, extra : group_args
  inc = name.startswith('libs') ? ['-I' + root / 'libs/include'] : []
  sources = []
  foreach s : group_sources[name]
    sources += files(root / s)
  endforeach
  # (the two headers precompiled; the files in tests_nopch.txt are in groups without)
  pch = {'libs': 'pch/pch_sources.h', 'libs_host': 'pch/pch_hosts.h'}
  groups += {name: static_library(name, sources, cpp_args: args + inc + extra, build_by_default: false,
    implicit_include_directories: false, cpp_pch: name in pch ? pch[name] : [])}
endforeach

foreach col : test_rows
  objects = []
  foreach o : col[3].split()
    part = o.split(':')
    objects += groups[part[0]].extract_objects(files(root / part[1]))
  endforeach
  executable(col[1], objects: objects, link_language: 'cpp', link_args: ['-Wl,--gc-sections', '-Wl,--allow-multiple-definition'] + col[2].split(),
    build_by_default: false)
endforeach
