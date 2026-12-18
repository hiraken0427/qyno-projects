"""Build a position-independent plot engine for both x64 targets."""
import os
import subprocess as sp
from pathlib import Path
from tempfile import TemporaryDirectory
with TemporaryDirectory() as work:
    out=Path(work)
    script=out/'plot.ld'
    script.write_text('ENTRY(qyno_plot) SECTIONS { . = 0; .text : { *(.text .text.*) *(.rodata .rodata.*) } /DISCARD/ : { *(.eh_frame*) *(.comment) *(.note*) } }')
    obj=out/'plot.o'
    elf=out/'plot.elf'
    sp.run([os.environ.get('CC','gcc'),'-Iinclude','-std=gnu11','-O2','-fPIC','-fvisibility=hidden',
            '-ffreestanding','-fno-builtin','-fno-stack-protector','-fno-asynchronous-unwind-tables',
            '-fno-jump-tables','-mno-red-zone','-maccumulate-outgoing-args','-Wall','-Wextra',
            '-c','src/features/plot/plot_runtime.c','-o',obj],check=True)
    # Plot requests cross the compiler/runtime boundary as builtin numbers.
    sp.run(['objcopy','-O','binary','--only-section=.plot_ids',obj,out/'ids'],check=True)
    ids = (out/'ids').read_bytes()
    names = [line.split('(',1)[1].split(',',1)[0].strip()
             for line in Path('src/features/plot/plot_api.def').read_text().splitlines()
             if line.startswith('PLOT_API(')]
    assert len(ids) == 4 * len(names)
    guards = ''.join(f'typedef char plot_id_{name}[(BI_PLOT_{name} == {int.from_bytes(ids[i:i+4],"little")}) ? 1 : -1];\n'
                     for i,name in zip(range(0,len(ids),4),names))
    sp.run(['ld','-T',script,'--gc-sections','-o',elf,obj],check=True)
    assert not sp.check_output(['nm','-u',elf])
    assert sp.check_output(['size',elf],text=True).splitlines()[-1].split()[1:3]==['0','0']
    entry=next(int(s.split()[0],16) for s in sp.check_output(['nm',elf],text=True).splitlines() if s.endswith(' T qyno_plot'))
    sp.run(['objcopy','-O','binary','--only-section=.text',elf,out/'code'],check=True)
    data=(out/'code').read_bytes()
    lines=['    '+','.join(f'0x{v:02x}' for v in data[i:i+16])+',' for i in range(0,len(data),16)]
    Path('generated/plot_blob.h').write_text('/* Regenerate with make plot-blob if any plot_id check fails. */\n'+guards+'#define PLOT_ENTRY %d\nstatic const unsigned char plot_blob[] = {\n'%entry+'\n'.join(lines)+'\n};\n')
