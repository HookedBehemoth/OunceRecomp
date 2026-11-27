# The engine side of cull_instances_view_e111: the e79 test's emulation (one file for both entries) run for entry 111
# (0x83647b20). Run: emu.py <cases.bin> <n> <seed> 111 (tests.tsv)
import os, runpy, sys
runpy.run_path(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'cull_instances_view_e79', 'emu.py'),
               run_name='__main__')
