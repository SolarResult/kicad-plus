Add-Type @'
using System;using System.Runtime.InteropServices;
public class D{[StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)]public struct M{[MarshalAs(UnmanagedType.ByValTStr,SizeConst=32)]public string n;public short sv,dv,sz,ex;public int f,x,y,o,fo;public short c,du,yr,tt,co;[MarshalAs(UnmanagedType.ByValTStr,SizeConst=32)]public string fn;public short lp;public int bpp,w,h,fl,fr,a,b,cc,d,e,g,i,j;}
[DllImport("user32.dll",CharSet=CharSet.Unicode)]public static extern int EnumDisplaySettingsW(string d,int i,ref M m);[DllImport("user32.dll",CharSet=CharSet.Unicode)]public static extern int ChangeDisplaySettingsW(ref M m,int f);
public static string Go(int w,int h){M m=new M();m.sz=(short)Marshal.SizeOf(typeof(M));string s="";for(int i=0;EnumDisplaySettingsW(null,i,ref m)!=0;i++){s+=m.w+"x"+m.h+" ";if(m.w==w&&m.h==h){m.f=0x180000;return "set: "+ChangeDisplaySettingsW(ref m,1);}}return "not found, only: "+s;}}
'@
[D]::Go(1920,1080)
Get-Process pcbnew -EA SilentlyContinue | Stop-Process -Force
