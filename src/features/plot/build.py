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
    sp.run(['ld','-T',script,'--gc-sections','-o',elf,obj],check=True)
    assert not sp.check_output(['nm','-u',elf])
    assert sp.check_output(['size',elf],text=True).splitlines()[-1].split()[1:3]==['0','0']
    entry=next(int(s.split()[0],16) for s in sp.check_output(['nm',elf],text=True).splitlines() if s.endswith(' T qyno_plot'))
    sp.run(['objcopy','-O','binary','--only-section=.text',elf,out/'code'],check=True)
    data=(out/'code').read_bytes()
    lines=['    '+','.join(f'0x{v:02x}' for v in data[i:i+16])+',' for i in range(0,len(data),16)]
    Path('generated/plot_blob.h').write_text('/* make plot-blob */\n#define PLOT_ENTRY %d\nstatic const unsigned char plot_blob[] = {\n'%entry+'\n'.join(lines)+'\n};\n')
