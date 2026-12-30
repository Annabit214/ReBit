#define _GNU_SOURCE
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <poll.h>
#include <pty.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <vterm.h>

enum { bg=0x0d141e, panel=0x172332, mint=0x55e6bf, ink=0xe2eef7,
       dim=0x91a8bf, cw=10, ch=22 };
static FT_Face face;
static uint32_t *pixels;
static int width, height, stride, cols, rows, drives;
static VTerm *term;
static VTermScreen *screen;

static void box(int x,int y,int w,int h,unsigned color) {
    for(int j=y;j<y+h && j<height;j++)
        for(int i=x;i<x+w && i<width;i++)
            if(i>=0 && j>=0) pixels[j*stride+i]=color;
}

static void glyph(int x,int y,unsigned c,unsigned fg,unsigned base) {
    if(c<=32 || FT_Load_Char(face,c,FT_LOAD_RENDER)) return;
    FT_GlyphSlot g=face->glyph;
    x+=g->bitmap_left;
    y+=17-g->bitmap_top;
    for(int j=0;j<(int)g->bitmap.rows;j++) {
        for(int i=0;i<(int)g->bitmap.width;i++) {
            if(x+i<0 || x+i>=width || y+j<0 || y+j>=height) continue;
            unsigned a=g->bitmap.buffer[j*g->bitmap.pitch+i], out=0;
            for(int b=0;b<24;b+=8)
                out|=((((fg>>b)&255)*a+((base>>b)&255)*(255-a))/255)<<b;
            pixels[(y+j)*stride+x+i]=out;
        }
    }
}

static void label(int x,int y,const char *s,unsigned fg,unsigned base) {
    for(;*s;s++,x+=cw) glyph(x,y,(unsigned char)*s,fg,base);
}

static unsigned rgb(VTermColor c) {
    vterm_screen_convert_color_to_rgb(screen,&c);
    return c.rgb.red*65536u+c.rgb.green*256u+c.rgb.blue;
}

static void shell(void) {
    VTermPos cursor;
    vterm_state_get_cursorpos(vterm_obtain_state(term),&cursor);
    for(int j=0;j<rows;j++) for(int i=0;i<cols;i++) {
        VTermScreenCell cell={0};
        vterm_screen_get_cell(screen,(VTermPos){j,i},&cell);
        unsigned fg=VTERM_COLOR_IS_DEFAULT_FG(&cell.fg)?ink:rgb(cell.fg);
        unsigned base=VTERM_COLOR_IS_DEFAULT_BG(&cell.bg)?bg:rgb(cell.bg);
        int x=24+i*cw,y=80+j*ch;
        if(cell.attrs.reverse) { unsigned tmp=fg; fg=base; base=tmp; }
        box(x,y,cw,ch,base);
        glyph(x,y,cell.chars[0],fg,base);
        if(i==cursor.col && j==cursor.row) box(x,y+20,cw,2,mint);
    }
}

static void disks(void) {
    char line[256], name[80];
    unsigned long long blocks;
    int y=132;
    label(28,87,"DEVICE                    SIZE       /proc/partitions",dim,bg);
    FILE *f=fopen("/proc/partitions","r");
    if(!f) return;
    while(fgets(line,sizeof line,f) && y<height-70) {
        if(sscanf(line,"%*u %*u %llu %79s",&blocks,name)!=2) continue;
        if(!strncmp(name,"ram",3) || !strncmp(name,"loop",4)) continue;
        snprintf(line,sizeof line,"/dev/%-16s %8.1f MiB",name,blocks/1024.);
        label(28,y,line,ink,bg);
        y+=30;
    }
    fclose(f);
}

static void frame(void) {
    box(0,0,width,height,bg);
    box(0,0,width,60,panel);
    for(int i=0;i<3;i++) box(22+i*8,34-i*6,5,8+i*6,mint);
    label(56,18,"ReBit",ink,panel);
    label(150,18,"Terminal",drives?dim:mint,panel);
    label(276,18,"Drives",drives?mint:dim,panel);
    box(drives?276:150,57,drives?60:80,3,mint);
    label(width-144,18,"LIVE  /  0.1",dim,panel);
    box(0,height-42,width,42,panel);
    label(24,height-33,"Ctrl+G  Switch view",mint,panel);
    label(width-266,height-33,"exit  Return to console",dim,panel);
    if(drives) disks(); else shell();
}

int main(void) {
    struct fb_var_screeninfo v;
    struct fb_fix_screeninfo f;
    struct termios old,raw;
    FT_Library lib;
    int fb=open("/dev/fb0",O_RDWR|O_CLOEXEC);
    if(getenv("REBIT_GUI") || fb<0 || ioctl(fb,FBIOGET_VSCREENINFO,&v) ||
       ioctl(fb,FBIOGET_FSCREENINFO,&f) || v.bits_per_pixel!=32 ||
       v.red.offset!=16 || v.green.offset!=8 || v.blue.offset ||
       v.xres<640 || v.yres<480 || f.line_length<v.xres*4 ||
       (uint64_t)f.line_length*v.yres>f.smem_len || tcgetattr(0,&old)) {
        puts("GUI needs a local 32-bit RGB framebuffer and a plain console.");
        return 1;
    }
    pixels=mmap(NULL,f.smem_len,PROT_READ|PROT_WRITE,MAP_SHARED,fb,0);
    if(pixels==MAP_FAILED || FT_Init_FreeType(&lib) ||
       FT_New_Face(lib,"/etc/mono.ttf",0,&face) || FT_Set_Pixel_Sizes(face,0,16))
        return 1;
    stride=f.line_length/4;
    width=v.xres; height=v.yres;
    cols=(width-48)/cw; rows=(height-138)/ch;
    term=vterm_new(rows,cols);
    vterm_set_utf8(term,1);
    screen=vterm_obtain_screen(term);
    vterm_screen_enable_altscreen(screen,1);
    vterm_screen_reset(screen,1);
    int master;
    struct winsize size={rows,cols,0,0};
    pid_t pid=forkpty(&master,NULL,&old,&size);
    if(pid<0) { perror("forkpty"); return 1; }
    if(!pid) {
        setenv("REBIT_GUI","1",1);
        setenv("TERM","xterm",1);
        printf("ReBit maintenance shell   /   root\n\n"
               "  fdisk -l     List disks and partitions\n"
               "  free -m      Show memory usage\n"
               "  mount        Show mounted filesystems\n\n");
        fflush(stdout);
        execl("/bin/sh","sh","-i",NULL);
        _exit(127);
    }
    raw=old;
    cfmakeraw(&raw);
    if(ioctl(0,KDSETMODE,KD_GRAPHICS) || tcsetattr(0,TCSANOW,&raw)) {
        ioctl(0,KDSETMODE,KD_TEXT);
        close(master);
        return 1;
    }
    frame();
    struct pollfd p[]={{0,POLLIN,0},{master,POLLIN,0}};
    char buf[4096];
    while(1) {
        int n=poll(p,2,drives?2000:-1);
        if(n<0 || (p[0].revents&(POLLHUP|POLLERR))) break;
        if(!n) frame();
        if(p[0].revents&POLLIN) {
            int len=read(0,buf,sizeof buf);
            if(len<=0) break;
            if(len==1 && buf[0]==7) { drives=!drives; frame(); }
            else if(!drives && write(master,buf,len)<0) break;
        }
        if(p[1].revents) {
            int len=read(master,buf,sizeof buf);
            if(len<=0) break;
            vterm_input_write(term,buf,len);
            while((len=vterm_output_read(term,buf,sizeof buf))>0)
                if(write(master,buf,len)<0) break;
            if(!drives) shell();
        }
    }
    tcsetattr(0,TCSANOW,&old);
    ioctl(0,KDSETMODE,KD_TEXT);
    close(master);
    waitpid(pid,NULL,0);
    return 0;
}
