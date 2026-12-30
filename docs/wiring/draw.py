"""Build Sunrail's US Letter wiring set. Python 3 + reportlab 4 + Lato + Liberation Mono.
Run from any directory and pass a destination PDF or use the default beside this script.
"""
from pathlib import Path
from reportlab.pdfgen import canvas
from reportlab.pdfbase import pdfmetrics as fm
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.lib.colors import HexColor as color
import sys, os
out=Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).with_name('Sunrail-V3-Wiring.pdf')
fonts=Path('/usr/share/fonts/truetype')
for n,f in [('L','artifacts/lato/Lato_400Regular.ttf'),('B','artifacts/lato/Lato_700Bold.ttf'),
            ('M','liberation/LiberationMono-Bold.ttf')]:
    fm.registerFont(TTFont(n,os.getenv('SUNRAIL_FONT_'+n, str(fonts/f))))
W,H=792,612
c=canvas.Canvas(str(out),pagesize=(W,H),invariant=1,pageCompression=1)
c.setTitle('Sunrail V3   /   Wiring and mounting   /   Rev B')
c.setAuthor('Sunrail')
navy='#102C40'; tx='#087970'; rx='#235DA4'; red='#B13F31'; ink='#173246'; grey='#476070'
muted='#D1DEE3'; light='#F1F6F7'; bg='#FCFDFE'; mint='#DFF3EC'; warn='#FFF1D8'; amb='#874609'
white='#FFFFFF'; dark='#374C5B'; medium='#86B7C5'
def box(x,y,w,h,fill=white,stroke=None,r=5,lw=1):
    if fill:c.setFillColor(color(fill))
    if stroke:c.setStrokeColor(color(stroke))
    c.setLineWidth(lw)
    c.roundRect(x,H-y-h,w,h,r,stroke=bool(stroke),fill=bool(fill))
def text(x,y,v,s=10,f='L',co=ink,align='l',lim=None):
    w=fm.stringWidth(v,f,s)
    if lim and w>lim+.05:print('width',round(w),lim,v)
    start=x-{'l':0,'c':w/2,'r':w}[align]
    assert start>=0 and start+w<=W,(v,start,w)
    c.setFont(f,s);c.setFillColor(color(co));c.drawString(start,H-y,v)
def line(x,y,a,b,col=grey,width=1.1,dash=False):
    c.setLineWidth(width);c.setDash([3,3] if dash else []);c.setStrokeColor(color(col))
    c.line(x,H-y,a,H-b);c.setDash([])
def dot(x,y,col=ink,r=2.6,inside=None):
    c.setLineWidth(1.15);c.setStrokeColor(color(col));c.setFillColor(color(inside or col))
    c.circle(x,H-y,r,fill=1,stroke=1)
def arrow(x,y,d,col):
    c.setFillColor(color(col));p=c.beginPath()
    p.moveTo(x+d*4,H-y);p.lineTo(x-d*4,H-y+3.6);p.lineTo(x-d*4,H-y-3.6);p.close()
    c.drawPath(p,stroke=0,fill=1)
def note(x,y,w,h,title,lines,warning=False):
    box(x,y,w,h,warn if warning else light,r=5)
    text(x+11,y+16,title,10.2,'B',amb if warning else tx,lim=w-21)
    for i,v in enumerate(lines):text(x+11,y+31+12.5*i,v,9.4,'L',ink,lim=w-21)
def head(i,title,tag):
    box(0,0,W,58,navy,r=0);box(0,0,7,58,'#25B6A7',r=0)
    text(27,22,'SUNRAIL     /     HELTEC V3      •      WIRED',9.2,'B','#9DDED8')
    text(26,46,title,19.5,'B',white);text(765,24,tag,10.4,'M',white,'r')
    text(765,44,f'REV B       {i:02d} / 04',10,'M','#9DDED8','r')
    line(25,581,767,581,muted)
    text(26,598,'SUNRAIL    /    hardware/field-bench     •     heltec_v3     +     heltec_v3_mesh',8.6,'M',grey)
    text(766,598,'Design reference   /   Verify actual hardware before connecting',8.9,'B',grey,'r')
def title(x,y,t):text(x,y,t,12.3,'B',navy)
def sub(x,y,t,w=740):text(x,y,t,10,'L',grey,lim=w)
def link(x,y,caption,url,lim=300):
    text(x,y,caption,9.2,'B',rx,lim=lim)
    c.linkURL(url,(x,H-y-3,x+fm.stringWidth(caption,'B',9.2),H-y+10),relative=0,thickness=0)
def uart(y,letter,station,baud,base,ids):
    b=letter=='B'
    title(26,y,letter+'    /    '+station)
    text(765,y,baud+'    •    8N1',10.2,'M',grey,'r')
    yy=y+10
    for x,w,cap,fill in [(26,174,'HELTEC   /   J3',light),(258,252,'ADuM1201   /   ISO-'+letter,mint),
                         (568,198,'JBD   /   BMS SOCKET' if b else 'MPPT   /   VE.DIRECT',light)]:
        box(x,yy,w,129,fill,muted);text(x+w/2,yy+16,cap,9.8,'B',navy,'c')
    line(384,yy+23,384,yy+122,tx,1,True)
    for i,(a,k,h,z,term,clr,d) in enumerate([
        ('3V3','1   VDD1','VDD2   8','VDD  /  HOLD' if b else 'Power +  /  CHECK','02',red,0),
        (f'GPIO{base}   RX','2   VOA','VIA   7','TX  to controller',str(base+11),rx,-1),
        (f'GPIO{base+1}   TX','3   VIB','VOB   6','RX  from controller',str(base+12),tx,1),
        ('GND-L','4   GND1','GND2   5','GND-B   /   BMS' if b else 'GND-V   /   MPPT','01',dark,0)]):
        cy=yy+36+25*i
        text(38,cy+3.5,'J3.'+term,10,'M',grey);text(189,cy+3.5,a,11,'M',clr,'r')
        text(271,cy+3.5,k,11,'M',clr);text(497,cy+3.5,h,11,'M',clr,'r')
        text(581,cy+3.5,str(ids[i]),11.5,'M',clr);text(608,cy+3.5,z,10.5,'B',clr,lim=149)
        line(200,cy,258,cy,clr,1.7)
        if i==0:
            line(510,cy,525,cy,clr,1.6);line(553,cy,568,cy,clr,1.6)
            box(523,cy-8,32,16,warn,amb,3,.7)
            text(539,cy+2.7,'B*' if b else 'A*',9,'M',amb,'c')
        else:line(510,cy,568,cy,clr,1.7)
        if d:
            for x in (229,539):arrow(x,cy,d,clr)
            for a1,a2 in [(333,373),(395,435)]:
                line(a1,cy,a2,cy,clr,1.3);arrow((a1+a2)/2,cy,d,clr)
        else:
            box(359,cy-6,50,11,mint,None,1)
            text(384,cy+3,'  ISOLATED  ',8.2,'B',grey,'c')
        for x in [200,258,510,568]:dot(x,cy,clr,2.6,white)
    if b:
        sub(26,y+155,'B*   Leave BMS pin 1 disconnected until its voltage, available current and UART levels are verified. See sheet 2.')
    else:sub(26,y+155,'A*   Confirm +5 V and the port current budget first. Only the Victron side of ISO-A may use this pin.')
def serial():
    head(1,'Isolated serial wiring','E01    /    POINT TO POINT')
    sub(26,78,'Pin numbers in the center refer to the IC. Map each breakout pad by continuity with the module disconnected. Arrows show data flow.')
    uart(104,'A','Victron SmartSolar   •   VE.Direct HEX','Serial2    19,200 baud',4,[4,3,2,1])
    uart(288,'B','Overkill Solar   •   JBD 4S UART','Serial1     9,600 baud',6,[1,2,3,4])
    note(26,460,362,105,'Where the isolation ends',[
        'Connect both pin 1s on the ICs to 3V3 and both pin 4s to GND-L.',
        'Use a separate 100 nF bypass at 1–4 and 8–5 on each module',
        'if absent. Add one 10 kOhm pull-up from each Heltec TX to 3V3.',
        'Leave GND-V and GND-B on their own field sides. Keep the',
        'barriers free of ground jumpers, cable shields and test leads.'])
    note(397,460,369,105,'Identify the BMS end first',[
        'The original Bluetooth module has the reverse pin order. Remove it.',
        'These numbers apply to the BMS socket in Overkill manual D.1.2.',
        'The exact JBD revision and header supply are unconfirmed.',
        'Do not use a visually similar pinout or route raw pack voltage to',
        'the ADuM1201. Both data lines are needed for polling.'],True)
    c.showPage()
def connectors():
    head(2,'Socket identification and field power','E02    /    PIN LOCATOR')
    title(26,83,'Heltec WiFi LoRa 32 V3   /   OLED facing you')
    sub(26,101,'USB-C at bottom. Both pin 1s are at the USB end. Mirror for solder side.',354)
    box(141,131,116,357,navy,None,9)
    box(165,192,68,163,'#081C2A',grey,3)
    text(199,266,'OLED',12,'M',medium,'c')
    box(178,470,42,26,muted,grey,4)
    box(190,126,18,14,muted,grey,2);dot(199,133,amb,4,white)
    for x in (160,238):box(x-6,446,12,14,muted,grey,3)
    text(199,517,'USB-C',10,'M',navy,'c')
    text(142,122,'J3',11,'B',navy);text(257,122,'J2',11,'B',navy,'r')
    j3=['GND','3V3','3V3','37','46','45','42','41','40','39','38','1','2','3','4','5','6','7']
    j2=['GND','5V','Ve','Ve','RX0','TX0','RST','0','36','35','34','33','47','48','26','21','20','19']
    roles={1:('GND-L',dark),2:('Logic',red),3:('Logic',red),7:('K4',tx),8:('SPST',rx),10:('K3',tx),
           13:('1-Wire',rx),15:('A RX',rx),16:('A TX',tx),17:('B RX',rx),18:('B TX',tx)}
    right={1:('GND-L',dark),2:('5V in',red),13:('K1',tx),14:('K2',tx)}
    for i in range(1,19):
        y=473-19*(i-1)
        for side,pins,use in [(-1,j3,roles),(1,j2,right)]:
            x=199+side*48
            val=pins[i-1]
            cap,co=use.get(i,('',grey))
            if cap:
                box(26 if side<0 else 265,y-8.4,107,16.8,light if co!=tx else mint,None,3)
                line(x,y,x+side*22,y,co,1.2)
            dot(x,y,white if cap else medium,3.5,co if cap else navy)
            if side<0:
                text(122,y+3,str(i).zfill(2),9.1,'M',co,'r')
                text(86,y+3,val,10,'M',co,'r')
                text(31,y+3,cap,9,'B',co)
            else:
                text(276,y+3,str(i).zfill(2),9.1,'M',co)
                text(302,y+3,val,10,'M',co)
                text(365,y+3,cap,9,'B',co,'r')
    text(30,544,'Number beside the pad = physical position. Next = board label.',9.3,'B',grey)
    text(30,559,'Use J3 3V3. J2 Ve is switched. RX0 and TX0 belong to the console.',9.3,'L',grey)
    line(385,78,385,565,muted)
    title(400,83,'Victron   /   look into the equipment socket')
    sub(400,101,'Orient the two key features up as in the VE.Direct drawing.',364)
    box(406,114,153,61,light,navy,1,1.7)
    for x in [417,515]:box(x,114,33,7,white,navy,0)
    for i,lab in enumerate(['GND','RX','TX','PWR']):
        x=425+38*i
        dot(x,137,navy,5,white);text(x,155,str(i+1),10,'M',navy,'c')
        text(x,168,lab,8,'M',[dark,rx,tx,red][i],'c')
    for i,v in enumerate(['Trace the loose pigtail by continuity.','The mating plug can appear mirrored.','Check pin 4 against pin 1. Confirm','normal UART mode on both data pins.']):
        text(574,124+i*14,v,9.2,'L',ink,lim=188)
    note(399,188,367,68,'A*    /    Supply for ISO-A only',[
        'SmartSolar MPPT normally uses 5 V. Verify voltage and UART swing.',
        'Allow at most 10 mA average and 20 mA for 5 ms, including LEDs.',
        'Keep the Heltec, sensors and relay coils off this supply.'])
    title(400,282,'Overkill   /   BMS-side JST-XH serial port')
    sub(400,299,'Numerical order only. Verify pin 1 on your actual board.',366)
    for j,(pin,fn,path) in enumerate([('1','VDD','Hold pending checks below'),('2','TX','BMS sends to ISO-B pin 7'),
                                       ('3','RX','BMS receives from ISO-B pin 6'),('4','GND','BMS reference to ISO-B pin 5')]):
        y=310+20*j
        box(399,y,367,19,light if j%2==0 else white,None,1)
        text(411,y+13,pin,10,'M',navy);text(441,y+13,fn,10,'M',[red,rx,tx,dark][j])
        text(510,y+13,path,9.5,'B',ink)
    note(399,405,367,112,'B*    /    Verify before fitting the supply jumper',[
        'A 5 V TTL port description does not establish the voltage on pin 1.',
        'Confirm the header supply, permitted current, TX swing and RX rating.',
        'Use pin 1 only if all match the field-side supply. Otherwise use a',
        'suitable local regulator or isolated supply referenced to BMS pin 4.',
        'ADuM1201 rails operate at 2.7–5.5 V. Match the UART levels, too.',
        'Leave the interface disconnected if the board revision is unclear.'],True)
    text(400,541,'Do not add wiring between BMS serial GND and B−, C− or P−.',9.5,'B',amb)
    text(400,557,'BMS pin 4 goes only to its field-side circuit. Never bypass the FETs.',9.5,'L',ink)
    c.showPage()
def controls():
    head(3,'Power, controls and sensors','E03    /    LOCAL I/O')
    title(26,82,'Supply distribution   /   external converter')
    for x,w,a,b in [(26,143,'Protected DC bus','Fuse at source'),(203,150,'External 12 V to 5 V','Regulated 5 V + GND-L')]:
        box(x,92,w,42,light,muted)
        text(x+w/2,109,a,10,'B',navy,'c');text(x+w/2,124,b,9,'L',grey,'c')
    for x,a in [(169,203)]:
        for y,co in [(107,red),(119,dark)]:line(x,y,a,y,co,1.6)
    for y,txt in [(101,'Heltec    /    5 V to J2.02     •     GND-L to J2.01'),
                  (125,'5 V relay version only    /    5 V to DC+     •     GND-L to DC−')]:
        box(431,y-10,335,21,light,muted,3)
        text(443,y+4,txt,9.8,'B',navy)
    # Paired conductors as a branch, no relay coil current via the controller
    line(353,113,389,113,navy,2);dot(389,113,navy)
    line(389,101,389,125,navy,2)
    for y in (101,125):line(389,y,431,y,navy,2)
    sub(26,151,'Branch 5 V at the converter output. Feed coils separately from the Heltec. Use protected negative, never raw B−. Avoid USB power backfeed.')
    title(26,179,'Relay commands   /   set all trigger jumpers to LOW')
    rows=[('J2.13','47','IN1','K1','Inverter request','Keep COM1 / NO1 open until the remote interface is verified.'),
          ('J2.14','48','IN2','K2','Heater request','COM2 / NO2 to an external heater driver enable circuit only.'),
          ('J3.10','39','IN3','K3','Auxiliary 1','COM3 / NO3 for a suitable low-voltage control load.'),
          ('J3.07','42','IN4','K4','Auxiliary 2','COM4 / NO4 for a suitable low-voltage control load.')]
    for i,(h,g,j,k,role,load) in enumerate(rows):
        y=189+25*i
        box(26,y,740,24,light if i%2==0 else bg,r=2)
        text(37,y+16,h,10,'M',grey);text(86,y+16,'GPIO'+g,10,'M',tx)
        line(133,y+12,179,y+12,tx,1.5);arrow(171,y+12,1,tx)
        text(187,y+16,j,10,'M',tx);text(226,y+16,k,10,'M',navy)
        text(255,y+16,role,10,'B',navy)
        line(355,y+12,365,y+12);dot(366,y+12,grey,1.8,white)
        line(367,y+11,381,y+5,grey);dot(383,y+12,grey,1.8,white);line(385,y+12,393,y+12)
        text(405,y+16,load,9.5,'L',ink,lim=357)
    note(26,297,740,55,'Verify every IN terminal before direct connection',[
        'This assumes 3.3 V compatible inputs with safe OFF bias at reset. If an input sources 5 V or fails to release at 3.3 V, use a compatible buffer',
        'that preserves active LOW operation. Confirm supply markings, trigger current and boot behavior with loads disconnected. Leave NC terminals unused.'],True)
    title(26,376,'S1    /    heater Auto permissive')
    title(403,376,'T1 + T2    /    shared 1-Wire bus')
    line(383,367,383,564,muted)
    def resistor(x,ytop,yend,label):
        line(x,ytop,x,yend,tx)
        box(x-3.5,ytop+7,7,yend-ytop-14,white,tx,0)
        text(x+9,(ytop+yend)/2+3,label,9.7,'B',tx)
    text(30,406,'J3.03    3V3',10,'M',red);line(115,402,163,402,red,1.6)
    resistor(163,402,447,'10 kOhm')
    text(30,451,'J3.08    GPIO41',10,'M',rx)
    line(127,447,234,447,rx,1.6);dot(163,447,rx,2.4)
    dot(235,447,navy,2.6,white);line(237,445,267,430,navy,1.6)
    dot(272,447,navy,2.6,white);line(275,447,299,447,dark,1.6)
    text(251,421,'S1',9.5,'B',navy,'c')
    text(302,443,'GND-L',9.7,'B',ink);text(302,456,'J3.01',9,'M',grey)
    note(26,480,344,86,'Maintained SPST   /   logic only',[
        'Open or broken wire inhibits K2. Closing permits Auto.',
        'A grounded fault could permit heating. Use a separate',
        'thermal cutoff, branch fuse and DC-rated power stage.',
        'Keep heater current and external voltage off GPIO41.'])
    for i,(h,pin,clr) in enumerate([('J3.03   3V3','3',red),('J3.13   GPIO2','2',rx),('J3.01   GND-L','1',dark)]):
        y=[401,435,461][i]
        text(404,y+3,h,10,'M',clr);line(493,y,681,y,clr,1.4)
        if i<2:dot(515,y,clr,2)
        for j,x in enumerate([598,681]):
            box(x,y-8,66,16,white,clr,3)
            text(x+33,y+3.2,'T'+str(j+1)+' '+pin+' '+['VDD','DQ','GND'][i],9.3,'M',clr,'c')
    resistor(515,401,435,'4.7 kOhm')
    note(400,480,366,86,'Two powered DS18B20s in parallel',[
        'One pull-up for the bus. Pin numbers are for bare TO-92 parts,',
        'flat face toward you, legs down, pins 1–3 from left to right.',
        'For sealed probes use the vendor pinout. Confirm ROM IDs and',
        'warm each probe separately before assigning the ambient role.'])
    c.showPage()
def template():
    head(4,'Bench checks and print template','M01    /    SCALE 1:1')
    title(26,84,'Relay PCB   /   73 × 50 × 18.5 mm')
    sub(26,102,'Print on US Letter at Actual size. Measure the scale bar first.')
    mm=72/25.4
    x=61;y=146;w=mm*73;h=mm*50
    box(x,y,w,h,light,navy,2,.9)
    tx1=x+mm*3;tx2=x+w-mm*3;ty1=y+2.75*mm;ty2=y+h-2.75*mm
    for px in (tx1,tx2):
        for py in (ty1,ty2):
            dot(px,py,navy,1.55*mm,white)
            line(px-7,py,px+7,py,grey,.45);line(px,py-7,px,py+7,grey,.45)
        line(px,ty1-7,px,125,grey,.6)
    line(tx1,129,tx2,129,grey,.7)
    for xx in (tx1,tx2):line(xx-2,131,xx+2,127,grey,.8)
    text(x+w/2,125,'67.0 mm',9.4,'M',navy,'c')
    for v in (ty1,ty2):
        line(tx2+7,v,290,v,grey,.6);line(282,v+2,286,v-2,grey,.8)
    line(284,ty1,284,ty2,grey,.7)
    text(293,(ty1+ty2)/2,'44.5',9.4,'M',navy);text(293,(ty1+ty2)/2+11,'mm',9.4,'M',navy)
    text(x+w/2,211,'4 × Ø3.1 mm',12,'B',navy,'c')
    text(x+w/2,228,'Overlay the unpowered PCB',9.5,'L',grey,'c')
    text(x+w/2,277,'TERMINALS   /   FRONT',8.8,'B',tx,'c')
    line(28,323,28+50*mm,323,navy,1.4)
    for i in range(6):line(28+10*i*mm,317,28+10*i*mm,329,navy,1.1)
    text(28+25*mm,312,'50 mm scale check',9.4,'B',navy,'c')
    for dx in [205,257]:
        box(dx,303,10.5*mm,15.3*mm,mint,tx,1)
        text(dx+5.25*mm,328,'A' if dx<250 else 'B',10,'M',tx,'c')
    text(28,359,'Short isolators    /    15.3 × 10.5 mm outlined at right',9.4,'L',grey)
    line(331,76,331,365,muted)
    title(347,84,'Commission in order')
    steps=[
     ('01','Check the two fit prints first',['Fit-relay uses the catalog pitch. Base slots are 3.1 × 4.1 mm along the short axis.',
      'Fit-ADuM checks the pocket and relief. Never force screws against a PCB.']),
     ('02','Trace the unplugged harnesses',['Match actual chip pins to module pads. Inspect isolation with supplies disconnected.',
      'Check local grounds for accidental bridges through USB, shields or test equipment.']),
     ('03','Verify field power and data levels',['Follow equipment shutdown procedures. Use a protected breakout for live checks.',
      'Measure each field rail against its own return. Keep unknown voltages off the ICs.']),
     ('04','Commission one UART at a time',['Check TX-to-RX direction and advancing frame counters. Compare PV voltage,',
      'pack voltage, current sign, temperatures and protection state with known readings.']),
     ('05','Test with loads removed',['Verify contacts on startup and reset. Open S1 during a heat request. Confirm K2',
      'drops out, the other channels stay independent and a bad selected probe inhibits.'])]
    for i,(num,cap,body) in enumerate(steps):
        y=105+i*52
        text(348,y,num,9.5,'M',tx);text(371,y,cap,10.4,'B',navy)
        for j,v in enumerate(body):text(371,y+14+12*j,v,9.5,'L',ink,lim=397)
    line(26,376,765,376,muted)
    title(26,398,'Drawing references   /   select to open')
    refs=[
      ('Heltec WiFi LoRa 32 V3.2    /    pp. 6–8, 13','https://resource.heltec.cn/download/WiFi_LoRa_32_V3/datasheet/HTIT-WB32LA_V3.2.pdf'),
      ('Analog Devices ADuM1201    /    Table 16','https://www.analog.com/media/en/technical-documentation/data-sheets/adum1200_1201.pdf#page=25'),
      ('Victron VE.Direct    /    physical interface, p. 2','https://www.victronenergy.com/upload/documents/VE.Direct-Protocol-3.34.pdf#page=2'),
      ('Victron FAQ    /    voltage and current limits, Q4–Q5','https://www.victronenergy.com/live/vedirect_protocol:faq'),
      ('Overkill Solar    /    BMS serial interface, D.1.2','https://www.soaringtasmania.org.au/wp-content/uploads/2022/08/Overkill_Solar_BMS_Instruction_Manual-4.pdf#page=68'),
      ('Overkill 4S 120 A    /    communication port','https://overkillsolar.com/Public_Domain_Photos/4S_BMS_Data_Sheet.pdf'),
      ('Analog Devices DS18B20    /    pins and power','https://www.analog.com/media/en/technical-documentation/data-sheets/ds18b20.pdf'),
      ('ElectroPeak    /    short ADuM1201 board reference','https://electropeak.com/adum1201-digital-isolator-module-for-usb-can'),
      ('Relay spacing    /    matching module listing','https://www.walmart.com/ip/19883113589'),
      ('Sunrail    /    Heltec V3 commissioning guide','https://github.com/Dustpan95/Sunrail/blob/hardware/field-bench/docs/Heltec-Wired.md')]
    for i,(label,url) in enumerate(refs):link(27+372*(i//5),418+18*(i%5),label,url,362)
    note(26,509,740,56,'Scope of the drawing',[
      'This is a low-voltage control harness. No AC wiring, inverter jack pinout or heater power circuit is implied. A relay command does not prove load state.',
      'The relay pitch and module dimensions come from matching listings. Compare them to the delivered hardware. Physical operation remains unverified.'])
    c.showPage()
if __name__=='__main__':
    serial();connectors();controls();template();c.save()
