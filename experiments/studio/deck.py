"""Build an original 1:1 reel deck in Cycles. Layout coordinates are in mm."""
from math import cos, sin, pi, sqrt, asin, atan2, radians
from pathlib import Path
import random

import bpy
from mathutils import Vector

TAU = 2*pi
rng = random.Random(72)
front = (pi/2, 0, 0)
sc = None


def point(xyz):
    return Vector(xyz)*.001


def material(name, color, metal=0, rough=.4, grain=0, emit=0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    shader = nt.nodes.get('Principled BSDF')
    shader.inputs['Base Color'].default_value = (*color, 1)
    shader.inputs['Metallic'].default_value = metal
    shader.inputs['Roughness'].default_value = rough
    if emit:
        shader.inputs['Emission Color'].default_value = (*color, 1)
        shader.inputs['Emission Strength'].default_value = emit
    if grain:
        uv = nt.nodes.new('ShaderNodeTexCoord')
        mapping = nt.nodes.new('ShaderNodeVectorMath')
        mapping.operation = 'MULTIPLY'
        mapping.inputs[1].default_value = (1, 12, 18) if metal else (4, 4, 4)
        nt.links.new(uv.outputs['Object'], mapping.inputs[0])
        noise = nt.nodes.new('ShaderNodeTexNoise')
        noise.inputs['Scale'].default_value = 220
        noise.inputs['Detail'].default_value = 2
        nt.links.new(mapping.outputs[0], noise.inputs['Vector'])
        bump = nt.nodes.new('ShaderNodeBump')
        bump.inputs['Strength'].default_value = grain
        bump.inputs['Distance'].default_value = .00008
        nt.links.new(noise.outputs['Fac'], bump.inputs['Height'])
        nt.links.new(bump.outputs[0], shader.inputs['Normal'])
    return m


def attach(name, data, pos, mat=None, parent=None, rot=(0, 0, 0)):
    ob = bpy.data.objects.new(name, data)
    sc.collection.objects.link(ob)
    ob.parent = parent
    ob.location = point(pos)
    ob.rotation_euler = rot
    if mat:
        data.materials.append(mat)
    return ob


def mesh(name, verts, faces, pos, mat, parent, bevel, rot):
    data = bpy.data.meshes.new(name)
    data.from_pydata([point(v) for v in verts], [], faces)
    data.update()
    ob = attach(name, data, pos, mat, parent, rot)
    if bevel:
        edge = ob.modifiers.new('Machined edge', 'BEVEL')
        edge.width = bevel*.001
        edge.segments = 3
        edge.harden_normals = True
        ob.modifiers.new('Normals', 'WEIGHTED_NORMAL')
    return ob


def box(pos, size, mat, bevel=0, parent=None, rot=(0, 0, 0)):
    verts = [(sx*size[0]/2, sy*size[1]/2, sz*size[2]/2)
             for sz in (-1, 1) for sx, sy in ((-1,-1),(1,-1),(1,1),(-1,1))]
    faces = [(3,2,1,0),(4,5,6,7)]+[(i,(i+1)%4,4+(i+1)%4,i+4) for i in range(4)]
    return mesh('Case', verts, faces, pos, mat, parent, bevel, rot)


def disc(pos, radius, thickness, mat, bevel=.15, parent=None, n=48, rot=front):
    verts = [(radius*cos(i*TAU/n),radius*sin(i*TAU/n),z*thickness/2)
             for z in (-1,1) for i in range(n)]
    faces = [tuple(reversed(range(n))), tuple(range(n,2*n))]
    faces += [(i,(i+1)%n,n+(i+1)%n,i+n) for i in range(n)]
    ob = mesh('Turned part', verts, faces, pos, mat, parent, bevel, rot)
    for poly in list(ob.data.polygons)[2:]:
        poly.use_smooth = True
    return ob


def line(points, width, mat, parent=None, closed=False):
    data = bpy.data.curves.new('Profile', 'CURVE')
    data.dimensions = '3D'
    data.bevel_depth = .001*width
    data.bevel_resolution = 2
    path = data.splines.new('POLY')
    path.points.add(len(points)-1)
    for item, v in zip(path.points, points):
        item.co = (*point(v), 1)
    path.use_cyclic_u = closed
    return attach('Trim', data, (0,0,0), mat, parent)


def ring(pos, r, width, mat, parent=None, n=96):
    x,y,z = pos
    line([(x+r*cos(i*TAU/n),y,z+r*sin(i*TAU/n)) for i in range(n)],width,mat,parent,True)


def text(body, pos, size, mat, parent=None, angle=0, align='CENTER'):
    data = bpy.data.curves.new('Lettering', 'FONT')
    data.body = body
    data.align_x = align
    data.align_y = 'CENTER'
    data.size = size*.001
    data.space_character = 1.08
    data.extrude = .000024
    return attach('Print',data,pos,mat,parent,(pi/2,angle,0))


def lamp(name, pos, target, size, power, color):
    data = bpy.data.lights.new(name,'AREA')
    data.shape = 'RECTANGLE'
    data.size, data.size_y = size[0]*.001, size[1]*.001
    data.energy, data.color = power, color
    ob = attach(name,data,pos)
    ob.rotation_euler = (point(target)-ob.location).to_track_quat('-Z','Y').to_euler()
    return ob


def screw(x,y,z,r=2.2):
    disc((x,y,z),r,.9,steel,.22,n=20)
    box((x,y-.465,z),(1.45*r,.09,.27*r),black,.03,rot=(0,rng.uniform(-1.5,1.5),0))


def flange(mat, parent):
    # A continuous plate with three rounded sector openings. Concentric
    # strips share their edges so even the inner lips catch the key light.
    verts, faces = [], []
    count = 180
    for i in range(count):
        a = TAU*i/count
        u = abs(i%60-30)
        b = sqrt(max(0,1-(max(0,u-14)/5)**2))
        for r in (15, 31+9*(1-b), 74-9*(1-b), 89):
            for y in (-.88,.88):
                verts.append((r*cos(a),y,r*sin(a)))
    for i in range(count):
        j = (i+1)%count
        for k in range(3):
            a, b = i*8+2*k, j*8+2*k
            if k==1 and 11<=i%60<49:
                faces.extend([(a,a+1,b+1,b),(a+2,b+2,b+3,a+3)])
                if i%60==11:
                    faces.append((a,a+2,a+3,a+1))
                if i%60==48:
                    faces.append((b,b+1,b+3,b+2))
            else:
                faces.extend([(a,a+2,b+2,b),(a+1,b+1,b+3,a+3)])
        a, b = i*8+6,j*8+6
        faces.append((a,a+1,b+1,b))
        faces.append((a-6,b-6,b-5,a-5))
    mesh('Slotted flange',verts,faces,(0,-9,0),mat,parent,.4,(0,0,0))


def turn(ob, start, speed, duration):
    for frame in (0,duration+2):
        ob.rotation_euler.y = start + speed*frame/sc.render.fps
        ob.keyframe_insert(data_path='rotation_euler',index=1,frame=frame)
    for curve in ob.animation_data.action.fcurves:
        for k in curve.keyframe_points:
            k.interpolation = 'LINEAR'


def reel(x, radius, start, frames):
    root = attach('Spindle',None,(x,-26,239))
    # Tape moves left to right along the lower tangent of each pack.
    turn(root,start,-381/radius,frames)
    disc((0,9,0),88.6,1.6,graphite,.5,root,144)
    disc((0,0,0),radius,7.8,tape,.3,root,160)
    for k in range(26):
        ring((0,-3.94,0),rng.uniform(30,radius),rng.uniform(.03,.22),tape_edge,root)
    flange(silver if x<0 else gun,root)
    ink = black if x<0 else ivory
    ring((0,-9.86,0),86.4,.3,ink,root,144)
    ring((0,-9.86,0),77,.18,ink,root,144)
    for i in range(3):
        a = i*TAU/3
        def at(r,y):
            return r*cos(a),y,r*sin(a)
        disc(at(25,-10.15),2.1,.8,ink,.15,root,20)
        disc(at(25,-10.6),1.1,.3,steel,.08,root,16)
        text(('D / 72','HIGH OUTPUT','19   38')[i],at(53,-9.93),5.6 if i==0 else 3.55,ink,root,-a)
        for j in range(4):
            r=78.5+j*.95
            line([(r*cos(a+q*.012),-10,r*sin(a+q*.012)) for q in range(-10,11)],.44,orange,root)
    for r,y,t,m in [(21,-11,3,black),(18,-13,3,steel),(16,-15,4,graphite),(11,-18,3,gun),
                    (8,-19.5,2,black),(4,-20,2.5,steel)]:
        disc((0,y,0),r,t,m,.6,root,64)
    for i in range(3):
        a=i*TAU/3
        box((11*cos(a),-18,11*sin(a)),(12,5,5),black,1,root,(0,-a,0))
    return root


def meter(x, channel, frames):
    z = 73
    box((x,-4,z),(74,9,46),black,3)
    box((x,-8,z),(69,4,40),steel,1.8)
    box((x,-10,z),(67,4,38),black,1.7)
    box((x,-12,z),(62,1.5,32),paper,.5)
    # A long pivot hidden below the rectangular scale.
    for j in range(33):
        a = -.65+1.3*j/32
        m = ink if j < 24 else red
        length = 3.5 if j%4==0 else 1.55
        def tick(r):
            return (x+r*sin(a), -12.94, z-29+r*cos(a))
        line([tick(40),tick(40-length)],.23 if j%4==0 else .13,m)
        if j%4==0:
            u,_,v=tick(33.6)
            text(['-20','10','7','5','3','1','0','1','3'][j//4],(u,-13,v),2.8,m,angle=a)
    text('VU',(x,-13,z-5),5.5,ink)
    text(channel,(x-25,-13,z-10),3.4,ink)
    box((x,-14,z-14),(62,2,5),black,.5)
    needle=attach('Needle '+channel,None,(x,-13.6,z-29))
    box((0,0,30),(0.68,.35,23),black,.15,needle)
    for frame in range(-1,frames+3):
        t=frame/sc.render.fps
        needle.rotation_euler.y = .07+.23*sin(11*t)+.17*cos(19*t+(x/60))+.08*sin(22*t)
        needle.keyframe_insert(data_path='rotation_euler',index=1,frame=frame)


def knob(x,z,r):
    disc((x,-3,z),r+2.1,5,black,.6)
    disc((x,-9,z),r,15,steel,1)
    disc((x,-13,z),r+.1,8,graphite,.3)
    for i in range(40):
        a=i*TAU/40
        disc((x+(r-.2)*cos(a),-13,z+(r-.2)*sin(a)),.55,7.4,gun,.14,n=8)
    disc((x,-18,z),r-.7,2,silver,.6)
    ring((x,-19,z),r-2,.22,gun)
    a = .84
    line([(x+d*cos(a),-19.25,z+d*sin(a)) for d in (r*.55,r-1)],.65,black)
    for i in range(21):
        a=-.78+4.70*i/20
        line([(x+d*cos(a),-.6,z+d*sin(a)) for d in (r+3,r+4.6+(i%2==0)*1.4)],.33,ivory)


def path():
    # Physical tape around guides and heads, running along the underside of
    # the packs. Line segments are common tangents, joined by circular arcs.
    wheels = [(-97,239,69),(-145,147,10),(-100,130,8),(-39,128,7),
              (39,128,7),(100,130,8),(145,147,10),(97,239,48)]
    for x,z,r in wheels[1:-1]:
        disc((x,-19,z),r+1,15,graphite,.7)
        disc((x,-27,z),r,13,steel,.7)
        disc((x,-34,z),r-.5,2,black,.55)
        disc((x,-36,z),r*.48,2,silver,.55)
        screw(x,-37.5,z,1.8)
    # Lower common external tangents keep the tape out of the packs.
    contact = []
    for (x,z,r),(u,v,s) in zip(wheels,wheels[1:]):
        d=sqrt((u-x)**2+(v-z)**2)
        a=atan2(v-z,u-x)-pi/2+asin((r-s)/d)
        contact.append(((x+r*cos(a),z+r*sin(a)),(u+s*cos(a),v+s*sin(a))))
    strip=[]
    for i,(a,b) in enumerate(contact):
        if i:
            x,z,r=wheels[i]
            p=strip[-1]
            start=atan2(p[1]-z,p[0]-x)
            end=atan2(a[1]-z,a[0]-x)
            turn=(end-start+pi)%TAU-pi
            for j in range(1,9):
                t=start+turn*j/9
                strip.append((x+r*cos(t),z+r*sin(t)))
        strip.extend((a,b))
    mesh('Quarter-inch oxide',[(x,y,z) for x,z in strip for y in (-29.2,-22.8)],
         [(i,i+1,i+3,i+2) for i in range(0,len(strip)*2-2,2)],(0,0,0),tape,None,0,(0,0,0))
    line([(x,-29.2,z) for x,z in strip],.34,tape_edge)


def deck(frames):
    # Front of the chassis lies in the XZ plane. Negative Y is toward camera.
    box((0,85,181),(422,166,351),black,7)
    for x in (-212,212):
        box((x,73,180),(18,166,355),walnut,3)
        box((x,-10.4,181),(1.8,1,341),wood_edge,.4)
        for yy in (22,131):
            box((x*.8,yy,5),(36,26,10),black,2)
    box((0,0,227),(406,5,250),gun,2)
    box((0,-.4,226),(402,5,248),case,1)
    box((0,-.6,57),(406,2,101),graphite,1)
    box((0,-2,109),(405,5,2),steel,.5)
    for x in (-194,194):
        for z in (18,97,119,340):
            screw(x,-3.3,z)
    for x in (-97,97):
        disc((x,-6,239),91.3,8,black,1,n=144)
        ring((x,-11,239),89.7,.9,gun,n=144)
        disc((x,-13,239),32,8,steel,.8)
    reel(-97,69,.27,frames)
    reel(97,48,1.33,frames)
    path()
    box((0,-17,135),(144,32,41),black,4)
    box((0,-33.5,135),(139,4,36),gun,2)
    box((0,-35.7,135),(136,1,32),graphite,.45)
    for x in (-61,61):
        screw(x,-36.5,135)
    text('D E G R A D E D',(0,-36.6,138),10,ivory)
    text('2 TRACK    /    STEREO    •    38 cm/s',(0,-36.6,128),3.45,ivory)
    for x in (-170,170):
        for j in range(4):
            box((x,-3.1,120+j*4),(26,1,2),black,.48)
    text('D–72',(-176,-3.1,339),10,ivory)
    text('OPEN REEL     /     HIGH FIDELITY',(144,-3.1,340),4,ivory)
    for i in range(5):
        box((i*5-10,-3.2,340),(2,1,6+i*1.5),orange,.1,rot=(0,.31,0))
    for x,channel in [(-41,'L'),(41,'R')]:
        meter(x,channel,frames)
    for x in (-150,-101,101,150):
        knob(x,66,16 if abs(x)==150 else 11)
        text(('MONITOR' if x<0 else 'LEVEL') if abs(x)==150 else ('INPUT' if x<0 else 'OUTPUT'),
             (x,-2.1,96),4,ivory)
    for i in range(6):
        x=(i-2.5)*25
        box((x,-6,27),(24,10,19),black,1.2)
        box((x,-12,27),(21,10,16),red if i==5 else gun,.9)
        text(['<<','>>','STOP','PLAY','II','REC'][i],(x,-17.2,27),3.9,ivory)
        if i in (3,5):
            box((x,-17.6,32),(12,.6,1.25),record if i==5 else green,.23)
    for x in (-177,-147,-117,117,147,177):
        disc((x,-4,24),8,6,steel,.6)
        disc((x,-8,24),6,3,black,.5)
        disc((x,-10,24),3.5,4,gun,.3)
        disc((x,-12.1,24),2.75,1,black,.3)
    for i in range(2):
        x=182
        z=63+18*i
        disc((x,-5,z),5,6,steel,.8)
        disc((x,-8,z),3.1,3.5,green if i else record,1.2)
    for i in range(21):
        box((0,45+i*4.5,357),(296,2.4,3),gun,1)


def room():
    # Rack equipment provides actual specular targets, occlusions and
    # out-of-focus sources at several distances behind the deck.
    box((0,90,-25),(2400,1550,50),walnut,4)
    box((0,1280,450),(4800,160,2000),black)
    for x in range(-1650,1700,48):
        box((x,1196,500),(38,36,1700),case,2)
    amber = material('Pilot / honey',(1,.29,.046),emit=9)
    cyan = material('Pilot / ice',(.08,.55,1),emit=7)
    for j,x in enumerate((-534,475,15)):
        y=(370,510,851)[j]
        box((x,y+141,313),(485,275,625),black,4)
        for i in range(7):
            z=46+i*88
            box((x,y,z),(466,16,83),graphite,2)
            for k in range(8):
                disc((x-184+k*48,y-14,z-9),12,22,gun,1,n=20)
                if i%2:
                    disc((x-183+k*48,y-11,z+19),4,6,rng.choice([amber,cyan,record,black]),.4,n=12)
                else:
                    box((x-184+k*48,y-10,z+21),(39,7,4),black,1)
            if i in (2,5):
                for k in range(2):
                    box((x+96*k-144,y-30,z),(91,24,60),black,4)
                    box((x+96*k-144,y-43,z),(81,2,47),paper,1)
        for side in (-1,1):
            box((x+238*side,y+122,316),(17,297,642),walnut,2)
    for x,y,z in ((-351,138,253),(351,185,274),(-268,630,450),(240,690,454)):
        box((x,y+6,z),(17,19,393),black,2)
        box((x,y-5,z),(5,4,372),amber if x<0 else cyan,1)
    for i in range(10):
        disc((rng.uniform(-390,390),rng.uniform(410,620),rng.uniform(376,584)),
             rng.uniform(3,9),7,rng.choice((amber,cyan)),1,n=16)
    # Each plug follows the tangent of its cable where it meets the sleeve.
    for i,col in enumerate((black,oxide)):
        cable=[(105+135*cos(.5+4.85*k/80),-137-62*sin(.5+4.85*k/80)+i*16,
                4+2*cos(pi*k/80)**2) for k in range(81)]
        line(cable,3.15,col)
        for end,prev in ((0,1),(-1,-2)):
            dx,dy,_=Vector(cable[end])-Vector(cable[prev])
            plug=attach('Jack',None,cable[end],rot=(0,0,atan2(dy,dx)))
            for offset,radius,length,mat in [(4,4,9,col),(19,6,22,gun),(16,6.1,4,col),
                                             (30,5.9,2,steel),(41,3.18,21,steel),
                                             (52.5,3.2,2,black),(56,3.18,5,steel)]:
                disc((offset,0,0),radius,length,mat,.18,plug,24,(0,pi/2,0))
    for i in range(3):
        ob=attach('Tape carton',None,(-343,32,13+26*i),rot=(0,0,.06-.07*i))
        box((0,0,0),(194,191,25),ivory if i==1 else graphite,1.8,ob)
        box((57,-95.6,0),(51,.5,22),orange,.3,ob)
        text('STEREO   /   1800 FT',(-32,-96,0),6,black if i==1 else ivory,ob)


def build(frames, width, samples, backend):
    global sc,black,case,gun,steel,graphite,walnut,wood_edge,oxide
    global tape,tape_edge,silver,ivory,ink,orange,red,record,green,paper
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc=bpy.context.scene
    sc.render.engine='CYCLES'
    sc.render.fps=50
    sc.render.resolution_percentage=100
    sc.render.resolution_x=width
    sc.render.resolution_y=width*3//4
    sc.render.image_settings.file_format='OPEN_EXR'
    sc.render.image_settings.color_depth='32'
    sc.render.image_settings.color_mode='RGB'
    sc.render.image_settings.exr_codec='ZIP'
    sc.render.use_persistent_data=True
    sc.render.use_motion_blur=True
    sc.render.motion_blur_shutter=1.
    sc.cycles.samples=samples
    sc.cycles.use_adaptive_sampling=False
    sc.cycles.max_bounces=4
    sc.cycles.diffuse_bounces=2
    sc.cycles.glossy_bounces=3
    sc.cycles.use_denoising=True
    sc.cycles.sample_clamp_direct=0
    sc.cycles.sample_clamp_indirect=0
    sc.cycles.use_animated_seed=False
    if backend!='CPU':
        prefs=bpy.context.preferences.addons['cycles'].preferences
        prefs.compute_device_type=backend
        prefs.refresh_devices()
        for dev in prefs.devices:
            dev.use=dev.type==backend
        if not any(dev.use for dev in prefs.devices):
            raise RuntimeError(f'{backend} device unavailable. Select --device CPU.')
        sc.cycles.device='GPU'
        if backend=='OPTIX':
            sc.cycles.denoiser='OPTIX'
    sc.world=bpy.data.worlds.new('Studio')
    sc.world.use_nodes=True
    sc.world.node_tree.nodes['Background'].inputs['Color'].default_value=(.035,.055,.095,1)
    black=material('Black ABS',(.007,.009,.012),.08,.39,.17)
    graphite=material('Anodized',(.027,.037,.048),.57,.28,.16)
    case=material('Blue enamel',(.065,.097,.125),.46,.34,.24)
    gun=material('Nickel',(.135,.168,.197),.84,.27,.17)
    silver=material('Alloy',(.58,.62,.64),.87,.29,.24)
    steel=material('Chrome',(.53,.57,.61),.96,.14,.055)
    walnut=material('Oiled walnut',(.114,.037,.016),0,.31,.6)
    wood_edge=material('Inlay',(.41,.16,.055),.22,.32)
    tape=material('Oxide',(.035,.011,.007),.17,.49)
    tape_edge=material('Windings',(.093,.042,.022),.29,.39)
    ivory=material('Lettering',(.85,.84,.73),.14,.42)
    ink=material('Black lacquer',(.002,.002,.003),0,.5)
    orange=material('Vermilion',(.79,.056,.006),.18,.32)
    oxide=material('Cable',(.225,.012,.005),0,.46)
    red=material('Record key',(.57,.009,.006),.1,.33)
    record=material('Red lamp',(1,.012,.002),emit=14)
    green=material('Run lamp',(.014,1,.51),emit=9)
    paper=material('Backlit scale',(1,.51,.155),emit=1.28)
    deck(frames)
    room()
    lamp('Window',(-485,-320,660),(0,0,140),(420,620),11,(.57,.77,1))
    lamp('Ceiling',(115,-60,760),(20,-10,125),(520,140),6,(1,.79,.61))
    lamp('Strip',(486,-280,255),(15,-20,200),(77,590),7,(1,.405,.18))
    lamp('Edge',(-321,213,487),(-39,1,264),(72,355),13,(.23,.65,1))
    lamp('Wall',(0,300,680),(420,650,200),(560,340),5,(.14,.48,.78))
    data=bpy.data.cameras.new('4.1 mm / f2')
    cam=attach('Observer',data,(0,-610,198))
    sc.camera=cam
    data.type='PERSP'
    data.lens=4.1
    data.sensor_fit='HORIZONTAL'
    data.sensor_width=3.6
    data.clip_start=.008
    data.clip_end=15
    data.dof.use_dof=True
    data.dof.aperture_fstop=2
    data.dof.aperture_blades=7
    # Render centred 20 ms shutter windows, including motion before and
    # after the two temporal boundaries of the selected clip.
    for frame in range(-1,frames+3):
        t=(frame-.5)/frames
        slide=.5-.5*cos(pi*t)
        cam.location=point((-232+391*slide,-592-35*slide,270-82*slide))
        target=point((-34+40*slide,-16,180-slide))
        cam.rotation_euler=(target-cam.location).to_track_quat('-Z','Y').to_euler()
        data.dof.focus_distance=(target-cam.location).length-.018
        cam.keyframe_insert(data_path='location',frame=frame)
        cam.keyframe_insert(data_path='rotation_euler',frame=frame)
        data.dof.keyframe_insert(data_path='focus_distance',frame=frame)
    sc.frame_start=1
    sc.frame_end=frames
    sc.frame_set(1)
    return sc
