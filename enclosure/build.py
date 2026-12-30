"""Sunrail WiFi LoRa 32 V3.  Millimetres.  Front cable edge at y=0.
Run with Python 3, CadQuery 2.7, NumPy and DejaVu Sans installed.
python enclosure/build.py path/to/new-output-directory
"""
from pathlib import Path
import itertools, sys, struct, zipfile
import cadquery as cq
import numpy as np

W,D,H = 182.,118.,45.    # outside, excluding 3 mm lid
T, FLOOR, L = 2.6, 3.2, 3.
NUT, NUT_H, CLEAR = 7.45,3.75,4.6
PILOT, TOGGLE, ANT = 2.75,6.45,6.65
RX,RY = 127,51          # relay board centre
RELAY = (73.,50.,18.5)    # purchased module envelope
PITCH = (67.,44.5)       # verify on the actual board with Fit-relay
BORE = 3.1               # PCB clearance hole
TRAVEL = 1.0             # extra length along Y on each base slot
SHORT = (10.5,15.3)      # X width and Y length, header rows toward +/-Y
GAP = .4                 # clearance per side
EXITS = (98,117,136,155)
AX = (30,62)            # isolated links
HX,HY = 16,62           # left edge and centreline of Heltec
SX,SY = 133,95          # switch
STAND = 13.6             # offset of H retainer from inside lid
OUT = Path(sys.argv[1] if len(sys.argv)>1 else 'case-output')
OUT.mkdir(exist_ok=True,parents=True)
ref = OUT/'reference'
ref.mkdir(exist_ok=True)
corners=list(itertools.product([9,W-9],[9,D-9]))
bars=[HX-6,HX+56]
mounts=list(itertools.product(bars,[HY-19,HY+19]))
pads=list(itertools.product([RX-PITCH[0]/2,RX+PITCH[0]/2],[RY-PITCH[1]/2,RY+PITCH[1]/2]))
def box(x,y,z,a,b,h,r=0):
    w=cq.Workplane('XY').box(a,b,h,centered=(True,True,False))
    if r:w=w.edges('|Z').fillet(r)
    return w.val().translate((x,y,z))
def cyl(x,y,z,d,h):
    return cq.Solid.makeCylinder(d/2,h,(x,y,z))
def text(s,x,y,sz,z=H+L-.48):
    return cq.Workplane('XY').text(s,sz,1.2,font='DejaVu Sans',kind='bold',
        halign='center',valign='center',combine=False).val().translate((x,y,z))
def joined(*ps):
    return ps[0].fuse(*ps[1:]).clean()
def boss(x,y,h,sgn):
    # Captive sliding nut. The thrust face is 18.8 mm below the screw head.
    block=box(x,y,0,14.4,14.4,h,2)
    return block.cut(cyl(x,y,h-25,CLEAR,9.2),cyl(x,y,h-15.6,CLEAR,17),
        box(x+sgn*4,y,h-15.8-NUT_H,16.5,NUT,NUT_H))
def saddle(x,y,w=18,length=23):
    # A horizontal tunnel under the module for 2.5 mm nylon lacing.
    return box(x,y,FLOOR-.1,w,length,6.1,1.8).cut(
        box(x,y,FLOOR+1.25,w+2,3.8,2.55))
def short_mount(x,y):
    # The centre land supports an insulated underside. Both end rows have
    # solder relief. The rim stops the PCB moving under connector insertion.
    a,b = SHORT[0]+2*GAP, SHORT[1]+2*GAP
    rim=box(x,y,FLOOR-.1,a+3.6,b+3.6,8.3,1.6)
    p=rim.cut(box(x,y,9.2,a,b,4),
        box(x,y,FLOOR+1.25,a+5,3.8,2.55))
    for side in [-1,1]:
        p=p.cut(box(x,y+side*(b/2-1.95),6.1,a,3.9,7))
    return p.clean()
def slot(x,y):
    if TRAVEL==0:return cyl(x,y,-1,BORE,10)
    return (cq.Workplane("XY",origin=(x,y,-1)).slot2D(BORE+TRAVEL,BORE,90)
            .extrude(10).val())
def relay_gauge():
    a,b,_=RELAY
    return box(RX,RY,0,a,b,1.6,1).cut(box(RX,RY,-1,a-11,b-11,4,2),
        *[cyl(x,y,-1,BORE,4) for x,y in pads]).clean()
def isolator_gauge():
    return joined(box(0,0,0,21,24,FLOOR,2),short_mount(0,0))
def bottom():
    s=box(W/2,D/2,0,W,D,H,8).cut(box(W/2,D/2,FLOOR,W-2*T,D-2*T,H,5.4))
    add=[boss(x,y,H,1 if x<W/2 else -1) for x,y in corners]
    add.extend(short_mount(x,25) for x in AX)
    add.extend(saddle(x,11,10,9) for x in EXITS)
    add.extend(saddle(x,100,10,9) for x in (42,72))
    cut=[]
    for x,y in pads:
        add.append(box(x,y,FLOOR-.2,15,15,4,2))
        cut.extend([box(x,y,-1,11,11,4.2,1.5),slot(x,y)])
    # USB cable clearance and wire lay-ins, all roofs open to the lid
    cut.append(box(0,HY,H-14,10,19,16))
    for x,w in [(x,10) for x in AX]+[(x,11) for x in EXITS]:
        cut.append(box(x,0,12, w,8,H))
    for x,w in [(42,11),(72,11)]:
        cut.append(box(x,D,13,w,8,H))
    # Optional SMA bulkhead, rear wall
    cut.append(cq.Solid.makeCylinder(ANT/2,8,(99,D-4,28),(0,1,0)))
    return s.fuse(*add).clean().cut(*cut).clean()
def cover():
    z=H+L
    s=cq.Workplane('XY').add(box(W/2,D/2,H,W,D,L,8)).faces('>Z').edges().chamfer(.65).val()
    add=[];cut=[]
    for x,y in corners:cut.append(cyl(x,y,H-1,CLEAR,L+2))
    for x,y in mounts:
        add.append(cyl(x,y,H-STAND,8,STAND+.1))
        cut.append(cyl(x,y,H-STAND-1,PILOT,11.5))
    # Guide board sides and ends, shoulders back up the header margins
    for sign in [-1,1]:
        add.append(box(HX+25,HY+sign*14.35,H-9.6,50,2.4,9.7,.7))
        add.append(box(HX+24,HY+sign*11.9,H-5.25,45,3.2,5.35,.65))
        for x in (HX-1.45,HX+51.65):
            add.append(box(x,HY+sign*10.8,H-9.6,2,4,9.7,.65))
    # Key the lid but leave openings for harnesses. Shallow inner lip
    for x,y,w,d in [(81,4.15,20,2.4),(126.5,4.15,6,2.4),(146,D-4.15,22,2.4),
                    (25,D-4.15,12,2.4),(W-4.15,60,2.4,47),(4.15,30,2.4,14)]:
        add.append(box(x,y,H-3,w,d,3.1,.65))
    # Drop-in cable combs carry no load. Leave room for sleeving.
    for x,y,w,low in ([(x,1.35,9,12) for x in AX]+
                      [(x,1.35,10,12) for x in EXITS]+[(42,D-1.35,10,13),(72,D-1.35,10,13)]):
        add.append(box(x,y,low+10,w,2.55,H-low-10+.1,.55))
    # 27.28 x 18.56 mm display glass, x centre 31.15 per Heltec drawing
    dx=HX+31.15
    for y in [HY-7.9,HY+7.9]:cut.append(cyl(HX+4.55,y,H-1,4.4,L+2))
    cut.extend([box(dx,HY,H-1,30,18,L+2,1.6),cyl(SX,SY,H-1,TOGGLE,L+2)])
    # Vents over relay bank. Short bridges only on the recessed lettering.
    for i in range(12):
        cut.append(box(93+i*5.65,47,H-1,2.65,24,L+2,1.3))
    cut += [text('SUNRAIL',52,96,9),text('V3',83,96,6),text('HEAT',110,95,5),
            text('AUTO',SX,SY+10.8,4.6),text('OFF',SX,SY-11.2,4.6),
            text('VE',30,10,4.6),text('JBD',62,10,4.6),
            text('DC',42,D-8,4.3),text('TEMP',72,D-8,4.3)]
    for i,x in enumerate(EXITS):cut.append(text('K'+str(i+1),x,22,4.8))
    for x,y,w in [(47,85,52),(47,39,52),(44,18,49),(126.5,29,72),(126.5,65,72)]:
        cut.append(box(x,y,z-.5,w,1.15,1,.54))
    return s.fuse(*add).clean().cut(*cut).clean()
def bridge():
    # Screws enter the posts from inside. No fasteners in the PCB.
    z=H-STAND-3
    s=joined(box(sum(bars)/2,HY,z,62,10,3,2),*[box(x,HY,z,8,46,3,3.95) for x in bars])
    return s.cut(*[cyl(x,y,z-1,3.55,5) for x,y in mounts]).clean()
def coupon():
    return joined(boss(9,9,26,1),box(24,9,0,47,17,3,2),
                  cyl(41,9,2,8,12)).cut(cyl(27,9,-1,TOGGLE,5),
                  cyl(41,9,3.5,PILOT,12)).clean()
def testplate():
    return box(9,9,26,16,16,L,2).cut(cyl(9,9,25,CLEAR,L+2))

def check_mesh(path):
    # Check the actual STL after rounding to float32, including directed edges.
    with open(path,'rb') as f:
        f.seek(80)
        n=struct.unpack('<I',f.read(4))[0]
        arr=np.fromfile(f,dtype=[('n','<f4',3),('tri','<f4',(3,3)),('q','u2')],count=n)
        assert len(arr)==n and not f.read(1)
    p=arr['tri'].astype(float)
    v,idx=np.unique(p.reshape(-1,3),axis=0,return_inverse=True)
    tri=idx.reshape(-1,3)
    a,b,c=p.transpose((1,0,2))
    vol=(a*np.cross(b,c)).sum()/6
    assert np.linalg.norm(np.cross(b-a,c-a),axis=1).min()>1e-10 and vol>0,path
    edges=np.concatenate([tri[:,[i,(i+1)%3]] for i in range(3)])
    assert np.unique(np.sort(edges,axis=1),axis=0,return_counts=True)[1].min()==2,path
    assert len(np.unique(edges,axis=0))==len(edges),path
    assert np.allclose(v.min(axis=0),0,atol=1e-5) and (v.max(axis=0)[:2]<[250,210]).all(),path
    return v,tri,vol

def mf(name,verts,faces):
    # Generic 3MF geometry in millimetres. Apply the printer's own slicer profile.
    xyz=''.join('<vertex x="%.9g" y="%.9g" z="%.9g"/>'%tuple(p) for p in verts)
    abc=''.join('<triangle v1="%d" v2="%d" v3="%d"/>'%tuple(t) for t in faces)
    with zipfile.ZipFile(OUT/(name+'.3mf'),'w',compression=8) as z:
        z.writestr('[Content_Types].xml','<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/></Types>')
        z.writestr('_rels/.rels','<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Target="/3D/3dmodel.model" Id="rel0" Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>')
        z.writestr('3D/3dmodel.model',f'<model unit="millimeter" xml:lang="en-US" xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02"><resources><object id="1" name="{name}" type="model"><mesh><vertices>{xyz}</vertices><triangles>{abc}</triangles></mesh></object></resources><build><item objectid="1"/></build></model>')
def export_part(name,s,flip=False):
    assert s.isValid() and len(s.Solids())==1,name
    if flip:s=s.rotate((0,0,0),(1,0,0),180)
    bb=s.BoundingBox()
    s=s.translate((-bb.xmin,-bb.ymin,-bb.zmin))
    path=OUT/(name+'.stl')
    s.exportStl(str(path),tolerance=.03,angularTolerance=.12,relative=False)
    v,t,vol=check_mesh(path)
    assert abs(s.Volume()-vol)<.002*s.Volume(),name
    mf(name,v,t)
    return f'{name:19} {str(np.round(v.max(axis=0),2)):25} {vol/1000:7.2f} cc  {len(t):6d} triangles'

def main():
    base,lid,keeper=bottom(),cover(),bridge()
    sample=lid.intersect(box(HX+25,HY,0,74,51,H+L+2)).clean()
    tests=[]
    for name,s in [('Base',base),('Lid',lid),('Retainer',keeper),('Fit-base',coupon()),('Fit-cap',testplate()),('Fit-Heltec',sample),
                   ('Fit-relay',relay_gauge()),('Fit-ADuM',isolator_gauge())]:
        line=export_part(name,s,name in ('Lid','Fit-Heltec'))
        tests.append(line)
        print(line,flush=True)
        if name in ['Base','Lid','Retainer']:
            s.exportStl(str(ref/(name+'.stl')),tolerance=.04,angularTolerance=.12,relative=False)
    items={'base':base,'lid':lid,'keeper':keeper}
    fixtures={'relay':box(RX,RY,12,*RELAY),
        'toggle':box(SX,SY,H-28,16,17,28),
        'heltec':box(HX+25.1,HY,H-8.2,50.2,25.5,1.6),
        'display':box(HX+31.15,HY,H-6.6,33.28,18.56,5),
        'back':box(HX+25,HY,H-11.8,44,18,3.6),
        'usb':box(8,HY,H-12.6,16,14,10),
        'isolator1':box(AX[0],25,9.2,*SHORT,14),
        'isolator2':box(AX[1],25,9.2,*SHORT,14)}
    for x in AX:
        for dy in (-6.35,6.35):
            fixtures[f"tails{x}_{dy}"]=box(x,25+dy,6.2,10,2.45,3)
    # Check a 2.5 mm stud through all 4 slots at travel limits and centre.
    for x,y in pads:
        for shift in [-TRAVEL/2,0,TRAVEL/2]:
            assert base.intersect(cyl(x,y+shift,.9,2.5,6.1)).Volume()<.0001
            assert base.intersect(cyl(x,y+shift,1.2,5.8,2)).Volume()<.0001
    tests.append(f'Relay {RELAY}, centres {PITCH}, slots {BORE} x {BORE+TRAVEL} mm. M2.5 studs and nut envelopes clear.')
    tests.append(f'Short module {SHORT}. Checked nominal pocket and two 3 mm solder tail envelopes per module.')
    for a,b in itertools.combinations({**items,**fixtures}.items(),2):
        if not (a[0] in items or b[0] in items):continue
        common=a[1].intersect(b[1]).Volume()
        assert common<.0001,(a[0],b[0],common)
    tests.append('Each part is one valid CAD solid. Positive volume, paired directed edges, no zero-area STL triangles.')
    tests.append('Checked printed parts against each other and against nominal unpopulated component envelopes.')
    tests.append('No physical fit, load, thermal, RF or printer testing. See README for all assumed dimensions.')
    assembly=cq.Assembly(name='Sunrail')
    for name,part in items.items():assembly.add(part,name=name)
    assembly.export(str(OUT/'Sunrail-V3.step'))
    (OUT/'Checks.txt').write_text('\n'.join(tests)+'\n')
    print('Solid, mesh and clearance checks passed')
if __name__=='__main__':
    main()
