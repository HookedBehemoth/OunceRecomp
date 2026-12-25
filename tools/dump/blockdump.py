"""A run's block dump (debug.blockdump=<present>: blockdump.tsv and blockdump.bin, libs/src/vk/vk_draw.cpp): its rows, and the
bytes a row names. A run is a folder of work/oot/runs/, by its name."""
import csv, os

RUNS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'work', 'oot', 'runs')


def load(run):
    """(the rows of blockdump.tsv as dicts, the bytes of blockdump.bin)"""
    folder = os.path.join(RUNS, run)
    with open(os.path.join(folder, 'blockdump.tsv'), newline='') as f:
        rows = list(csv.DictReader(f, delimiter='\t'))
    with open(os.path.join(folder, 'blockdump.bin'), 'rb') as f:
        return rows, f.read()


def data(blob, row):
    """the bytes of one row"""
    off, n = int(row['bin_off']), int(row['bin_len'])
    return blob[off:off + n]
