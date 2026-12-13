// [personal] Research clutter models for detail_props.cpp (included inside
// its anonymous namespace, after the other models): lab glassware, binders,
// keyboards, broken monitors, data cartridges, toppled stools, crate planks,
// spent casings, wire bundles and crumpled paper. Dull colours only: no key
// reds, blues or yellows, nothing shaped like an ammo box or a potion.
const Rgb glassPale={0.62f,0.70f,0.76f},glassEdge={0.82f,0.88f,0.92f},residue={0.42f,0.30f,0.12f},
    paperWhite={0.84f,0.83f,0.79f},paperYellow={0.80f,0.75f,0.56f},casingBeige={0.62f,0.60f,0.53f},casingGrey={0.36f,0.36f,0.38f},
    screenDark={0.07f,0.08f,0.09f},brass={0.62f,0.48f,0.20f},plank={0.46f,0.38f,0.25f};

Grid glassware(Rng &rng) {
    int type=rng.range(0,2);
    if(type==0) {
        // A beaker tipped over, hollow, its residue run out of the open end.
        Grid g(11,7,5);
        int length=rng.range(4,6);
        for(int x=0;x<length;++x)for(int y=0;y<5;++y)for(int z=0;z<5;++z) {
            float dy=y-2.0f,dz=z-2.0f,d=dy*dy+dz*dz;
            if(d>5.0f)continue;
            if(d<2.0f&&x>0)continue;                                    // hollow, open at the far end
            g.set(x,y+1,z,jitter(rng,z>=3?glassEdge:glassPale,0.05f));
        }
        for(int x=length;x<length+rng.range(2,4);++x)for(int y=2;y<5;++y)if(rng.chance(0.7f))g.set(x,y,0,jitter(rng,residue,0.1f));
        return g;
    }
    if(type==1) {
        // The bottom of a flask, its top broken off, and the shards.
        Grid g(10,10,4);
        for(int x=0;x<g.w;++x)for(int y=0;y<g.d;++y)for(int z=0;z<3;++z) {
            float d=std::hypot(x+0.5f-5,y+0.5f-5);
            if(d>2.8f||(d<1.6f&&z>0))continue;
            if(z==2&&rng.chance(0.45f))continue;                        // jagged rim
            g.set(x,y,z,jitter(rng,z==0?glassPale*0.85f:glassPale,0.06f));
        }
        g.set(5,5,0,residue);g.set(4,5,0,residue*0.9f);
        for(int i=0;i<rng.range(3,5);++i){int x=rng.range(0,g.w-1),y=rng.range(0,g.d-1);if(g.get(x,y,0)<0)g.set(x,y,0,jitter(rng,glassEdge,0.05f));}
        return g;
    }
    // A test tube rack with a few tubes, some snapped off.
    Grid g(11,5,6);
    Rgb metal=jitter(rng,steel,0.1f);
    for(int x=0;x<11;++x)for(int y=0;y<4;++y)g.set(x,y,0,metal*0.8f);
    for(int z=1;z<=2;++z){g.set(0,1,z,metal);g.set(10,1,z,metal);g.set(0,2,z,metal);g.set(10,2,z,metal);}
    for(int x=0;x<11;++x)for(int y=1;y<3;++y)if(!((x==2||x==4||x==6||x==8)&&y==1))g.set(x,y,3,metal);
    static const Rgb contents[3]={{0.42f,0.30f,0.12f},{0.25f,0.32f,0.15f},{0.38f,0.30f,0.42f}};
    for(int x:{2,4,6,8}) {
        if(rng.chance(0.25f))continue;
        int top=rng.chance(0.3f)?3:rng.range(4,5);
        Rgb fill=contents[rng.range(0,2)];
        for(int z=1;z<=top;++z)g.set(x,1,z,z<=2&&rng.chance(0.6f)?fill:glassPale);
    }
    return g;
}
Grid binder(Rng &rng) {
    static const Rgb covers[4]={{0.12f,0.12f,0.13f},{0.30f,0.30f,0.31f},{0.60f,0.53f,0.37f},{0.22f,0.26f,0.20f}};
    Rgb cover=jitter(rng,covers[rng.range(0,3)],0.06f),pages=rng.chance(0.5f)?paperWhite:paperYellow;
    if(rng.chance(0.35f)) {
        // Lying open, rings up.
        Grid g(15,9,2);
        for(int x=0;x<14;++x)for(int y=0;y<8;++y) {
            g.set(x,y,0,cover*(x==6||x==7?0.8f:1.0f));
            if(x!=6&&x!=7&&x>0&&x<13&&y>0&&y<7)g.set(x,y,1,jitter(rng,pages,0.04f)*((y%2)?0.92f:1.0f));
        }
        for(int y:{2,5})g.set(rng.chance(0.5f)?6:7,y,1,steel*1.2f);
        return g;
    }
    // Closed, sometimes two stacked askew.
    Grid g(10,10,5);
    int stack=rng.chance(0.3f)?2:1;
    for(int k=0;k<stack;++k) {
        int ox=k*rng.range(1,2),oy=k*rng.range(0,2),z0=k*3;
        Rgb c=k?jitter(rng,covers[rng.range(0,3)],0.06f):cover;
        for(int x=0;x<7;++x)for(int y=0;y<8;++y) {
            g.set(ox+x,oy+y,z0,c*0.9f);g.set(ox+x,oy+y,z0+2,c);
            g.set(ox+x,oy+y,z0+1,x==0?c*0.8f:(x==6||y==0||y==7)?jitter(rng,pages,0.05f):c*0.85f);
        }
    }
    return g;
}
Grid keyboard(Rng &rng) {
    Grid g(16,9,2);
    Rgb shell=rng.chance(0.5f)?jitter(rng,casingBeige,0.05f):jitter(rng,casingGrey,0.05f),keys=shell*0.8f;
    bool broken=rng.chance(0.35f);
    for(int x=1;x<14;++x)for(int y=1;y<6;++y) {
        if(broken&&x>=11&&y<=2)continue;                                // a corner snapped off
        g.set(x,y,0,shell);
        if(x>1&&x<13&&y>1&&y<5) {
            if(rng.chance(0.1f))continue;                              // missing keys
            bool space=y==2&&x>=5&&x<=9;
            g.set(x,y,1,space?shell*1.05f:keys*((x+y)&1?1.0f:0.88f));
        }
    }
    int y=5;for(int x=7;x<16&&y<9;++x){g.set(x,y,0,{0.10f,0.10f,0.11f});if(rng.chance(0.4f))++y;}
    if(broken)for(int i=0;i<3;++i)g.set(rng.range(11,15),rng.range(0,2),0,keys);
    return g;
}
Grid monitor(Rng &rng) {
    Rgb shell=rng.chance(0.5f)?jitter(rng,casingBeige,0.05f):jitter(rng,casingGrey,0.05f);
    if(rng.chance(0.6f)) {
        // On its back, the screen up and cracked.
        Grid g(10,10,6);
        for(int x=1;x<9;++x)for(int y=1;y<8;++y)for(int z=0;z<5;++z) {
            if(z<3&&(x==1||x==8||y==1||y==7))continue;                 // the tapered back
            bool face=z==4&&x>=2&&x<=7&&y>=2&&y<=6;
            g.set(x,y,z,face?screenDark:shell*(z==4?1.05f:0.9f));
        }
        // Cracks across the glass, and a hole knocked in.
        int cx=rng.range(3,6),cy=rng.range(3,5);
        for(int k=0;k<6;++k){int x=cx+rng.range(-2,2),y=cy+rng.range(-2,2);if(x>=2&&x<=7&&y>=2&&y<=6)g.set(x,y,4,glassEdge*0.8f);}
        g.clear(cx,cy,4);
        for(int i=0;i<3;++i){int x=rng.range(0,9),y=rng.range(0,9);if(g.get(x,y,0)<0)g.set(x,y,0,glassEdge);}
        return g;
    }
    // Pieces: a slab of the casing, a corner, glass and a dark bit of screen.
    Grid g(12,12,3);
    for(int x=0;x<6;++x)for(int y=0;y<4;++y)if(!(x==5&&y==3))g.set(x+1,y+1,0,shell);
    for(int x=0;x<3;++x){g.set(8+x,7,0,shell*0.9f);g.set(8,7+x,0,shell*0.9f);g.set(8,7,1+(x>1),shell);}
    for(int x=0;x<3;++x)for(int y=0;y<2;++y)g.set(2+x,8+y,0,screenDark);
    for(int i=0;i<5;++i){int x=rng.range(0,11),y=rng.range(0,11);if(g.get(x,y,0)<0)g.set(x,y,0,glassEdge);}
    return g;
}
Grid cartridges(Rng &rng) {
    Grid g(13,13,2);
    int n=rng.range(3,6);
    for(int i=0;i<n;++i) {
        int x=rng.range(0,g.w-3),y=rng.range(0,g.d-3),z=g.top(x,y,x+2,y+2);
        if(z>1)continue;
        Rgb body=jitter(rng,rng.chance(0.5f)?Rgb{0.13f,0.13f,0.14f}:Rgb{0.26f,0.26f,0.27f},0.05f);
        bool along=rng.chance(0.5f);
        for(int a=0;a<3;++a)for(int b=0;b<3;++b) {
            Rgb c=body;
            if(a==1&&b==1)c={0.70f,0.66f,0.55f};                       // the label
            else if((along?b:a)==0&&a!=b)c=steel*1.2f;                 // the shutter
            g.set(x+a,y+b,z,c);
        }
    }
    return g;
}
Grid stool(Rng &rng) {
    // On its side: the seat a disc standing up, the legs along x.
    Grid g(12,10,7);
    Rgb seat=jitter(rng,rng.chance(0.5f)?Rgb{0.36f,0.33f,0.28f}:Rgb{0.30f,0.32f,0.27f},0.06f),leg=jitter(rng,steel,0.08f);
    for(int y=0;y<g.d;++y)for(int z=0;z<g.h;++z) {
        float d=std::hypot(y+0.5f-5,z+0.5f-3.2f);
        if(d<3.1f){g.set(0,y,z,seat*0.9f);g.set(1,y,z,seat);}
    }
    float spin=rng.unit()*2;
    for(int k=0;k<3;++k) {
        float a=spin+k*2.094f;
        for(int x=2;x<12;++x) {
            float spread=1.6f+x*0.12f;
            int y=(int)std::lround(4.5f+std::cos(a)*spread),z=(int)std::lround(2.7f+std::sin(a)*spread);
            if(z<0)z=0;
            g.set(x,y,z,leg*(x==6?1.2f:1.0f));
        }
    }
    return g;
}
Grid crateBits(Rng &rng) {
    Grid g(14,12,3);
    int n=rng.range(3,5);
    for(int i=0;i<n;++i) {
        bool along=rng.chance(0.5f);
        int length=rng.range(5,9),x=rng.range(0,along?g.w-length:g.w-2),y=rng.range(0,along?g.d-2:g.d-length);
        int z=std::min(g.h-1,g.top(x,y,along?x+length-1:x+1,along?y+1:y+length-1));
        Rgb c=jitter(rng,plank,0.12f);
        for(int k=0;k<length;++k)for(int w=0;w<2;++w) {
            if((k==0||k==length-1)&&rng.chance(0.4f))continue;          // splintered ends
            g.set(along?x+k:x+w,along?y+w:y+k,z,c*(w?0.85f:1.0f));
        }
        if(rng.chance(0.5f))g.set(along?x+1:x,along?y:y+1,std::min(g.h-1,z+1),steel*0.8f); // a nail
    }
    return g;
}
Grid casings(Rng &rng) {
    Grid g(13,13,2);
    int n=rng.range(5,10);
    for(int i=0;i<n;++i) {
        int x=(int)std::lround(6+(rng.unit()+rng.unit()-1)*6),y=(int)std::lround(6+(rng.unit()+rng.unit()-1)*6);
        Rgb c=jitter(rng,brass,0.1f);
        if(rng.chance(0.2f)){g.set(x,y,0,c);g.set(x,y,1,c*0.6f);continue;} // standing, mouth up
        bool along=rng.chance(0.5f);
        g.set(x,y,0,c);g.set(along?x+1:x,along?y:y+1,0,c*0.62f);
    }
    return g;
}
Grid wires(Rng &rng) {
    Grid g(17,9,2);
    static const Rgb colors[5]={{0.10f,0.10f,0.11f},{0.35f,0.35f,0.36f},{0.38f,0.16f,0.10f},{0.45f,0.36f,0.14f},{0.14f,0.26f,0.14f}};
    int n=rng.range(3,5);
    for(int i=0;i<n;++i) {
        Rgb c=jitter(rng,colors[rng.range(0,4)],0.08f);
        int y=rng.range(2,6),start=rng.range(0,3),end=rng.range(12,16);
        for(int x=start;x<=end;++x) {
            if(rng.chance(0.3f))y=std::clamp(y+(rng.chance(0.5f)?1:-1),0,g.d-1);
            g.set(x,y,g.get(x,y,0)>=0?1:0,c);
        }
        if(rng.chance(0.4f)){g.set(end,y,0,steel);if(end+1<g.w)g.set(end+1,y,0,steel*0.8f);} // a plug
    }
    return g;
}
Grid paperBall(Rng &rng) {
    Grid g(10,10,4);
    int n=rng.range(1,3);
    for(int i=0;i<n;++i) {
        float r=1.2f+rng.unit()*0.7f,cx=r+1+rng.unit()*(g.w-2*r-2),cy=r+1+rng.unit()*(g.d-2*r-2);
        Rgb tone=rng.chance(0.6f)?paperWhite:paperYellow;
        for(int x=0;x<g.w;++x)for(int y=0;y<g.d;++y)for(int z=0;z<g.h;++z) {
            float d=std::hypot(x+0.5f-cx,y+0.5f-cy,z+0.5f-r);
            if(d>r+(rng.unit()-0.5f)*0.5f)continue;
            Rgb c=jitter(rng,tone,0.16f);
            if(rng.chance(0.1f))c=c*0.6f;                              // a fold or a line of print
            g.set(x,y,z,c);
        }
    }
    return g;
}
