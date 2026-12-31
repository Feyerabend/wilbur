import java.applet.*; import java.awt.*; import java.util.*;
interface Shape0 { int K = 7; double area(); }
class Sq implements Shape0, Cloneable { double s; Sq(double s){this.s=s;} public double area(){return s*s;} public Object clone() { try { return super.clone(); } catch (CloneNotSupportedException e) { return null; } } }
class Ci implements Shape0 { double r; Ci(double r){this.r=r;} public double area(){return Math.PI*r*r;} public String toString(){return "Ci "+r;} }
class MyEx extends Exception { MyEx(String s){super(s);} }
class Taker extends Thread { Vector out; Taker(Vector v){out=v;}
  public void run() { synchronized(out) { while(out.size()<3) try { out.wait(); } catch (InterruptedException e) {} } System.out.println("wait="+out); } }
class Giver extends Thread { Vector out; Giver(Vector v){out=v;}
  public void run() { for(int i=0;i<3;i++) { try { Thread.sleep(100); } catch (InterruptedException e) {} synchronized(out) { out.addElement(new Integer(i)); out.notifyAll(); } } } }
public class Lang extends Applet {
  static int count = init0(); static int init0() { return 41; }
  static void p(String n, Object v) { System.out.println(n + "=" + v); }
  static int fin() { int x=1; try { x=2; throw new RuntimeException("q"); } catch (RuntimeException e) { x+=10; return x; } finally { count++; } }
  static int rec(int n) { return n==0?0:1+rec(n-1); }
  static synchronized long fact(int n) { return n<2?1:n*fact(n-1); }
  public void init() {
    p("static", ""+count); p("fin", ""+fin()+" "+count);
    p("int", ""+(Integer.MAX_VALUE+1)+" "+(-7/2)+" "+(-7%3)+" "+(-7>>1)+" "+(-7>>>28)+" "+(5^3)+" "+(Integer.MIN_VALUE/-1));
    p("long", ""+(1L<<40)+" "+Long.MAX_VALUE+" "+(-9L/2)+" "+(Long.MIN_VALUE%-1L)+" "+fact(20));
    p("float", ""+(1f/3)+" "+(1.0/3)+" "+1e10+" "+1e-5+" "+100.0+" "+(0.0/0)+" "+(-1/0.0)+" "+123456.789+" "+0.001+" "+1.5e300*1e10);
    p("cast", ""+(int)3.99+" "+(int)-3.99+" "+(byte)200+" "+(char)66+" "+(short)70000+" "+(int)1e20+" "+(long)-1e30+" "+(int)Float.NaN);
    String s = "Hello, World"; p("str", s.toUpperCase()+s.indexOf("World")+s.substring(7)+s.replace('l','L')+s.lastIndexOf('o')+s.equals("Hello, "+"World")+s.compareTo("Help")+" "+s.startsWith("Hell")+s.endsWith("d")+"  x ".trim()+"|"+s.hashCode()+" "+(s=="Hello, World")+" "+s.charAt(4)+s.length());
    StringBuffer b = new StringBuffer(); for (int i=0;i<5;i++) b.append(i).append(','); b.setLength(b.length()-1); b.insert(0,"[").append(']'); p("sb", b.reverse().toString());
    int[][] m = new int[3][4]; m[1][2]=5; int[] c=(int[])m[1].clone(); c[2]++; p("arr", ""+m[1][2]+c[2]+m.length+m[0].length); long[] l={1,2}; double[] d={1.5,2}; char[] ch={'a','b'}; boolean[] bo=new boolean[2]; bo[1]=true; byte[] by={(byte)255}; short[] sh={-3}; float[] fl={2.5f}; p("arr2",""+l[1]+d[0]+ch[1]+bo[1]+bo[0]+by[0]+sh[0]+fl[0]+new String(ch));
    Vector v = new Vector(); v.addElement(new Sq(2)); v.addElement(new Ci(1)); double t=0; for (Enumeration e=v.elements(); e.hasMoreElements();) t+=((Shape0)e.nextElement()).area(); p("vec",""+t+" "+v+" "+Shape0.K);
    Hashtable h = new Hashtable(); for (int i=0;i<50;i++) h.put("k"+i,new Integer(i*i)); p("hash",""+h.get("k7")+h.size()+h.containsKey("x")+h.get("nope"));
    StringTokenizer st = new StringTokenizer("a b,c"," ,"); String q=""; while(st.hasMoreTokens()) q+=st.nextToken()+"/"; p("tok",q);
    try { Object o="x"; Integer i=(Integer)o; } catch (ClassCastException e) { p("cce",e); }
    try { int[] z=new int[2]; z[2]=1; } catch (ArrayIndexOutOfBoundsException e) { p("aioobe",e); }
    try { String n=null; n.length(); } catch (NullPointerException e) { p("npe",e); }
    try { p("x",""+1/(count-count)); } catch (ArithmeticException e) { p("ae",e.getMessage()); }
    try { throw new MyEx("mine"); } catch (Exception e) { p("my",e); }
    try { Integer.parseInt("12x"); } catch (NumberFormatException e) { p("nfe",e); }
    try { rec(100000); } catch (StackOverflowError e) { p("so",e); }
    try { Object[] z=new Object[60]; for(int i=0;i<60;i++) z[i]=new int[1000000]; } catch (OutOfMemoryError e) { p("oom",e); }
    try { Object[] z=new String[1]; z[0]=new Integer(1); } catch (ArrayStoreException e) { p("ase",e); }
    try { Object z=Class.forName("Sq2"); } catch (ClassNotFoundException e) { p("cnf",e); }
    p("cls", getClass().getName()+" "+new int[0].getClass().getName()+" "+getClass()+" "+(v instanceof Vector)+(v.elementAt(0) instanceof Shape0)+(null instanceof Object));
    p("clone", ""+((Sq)new Sq(3).clone()).area()); p("rec", ""+rec(500));
    switch (count) { case 1: p("sw","bad"); break; case 42: p("sw","ok"); break; default: p("sw","bad"); } switch ('z') { case 'a': break; case 'z': p("sw2","ok"); case 1000: p("sw3","fall"); }
    p("param", getParameter("msg")+" "+getParameter("none")+" "+getCodeBase()+" "+getDocumentBase()+" "+size());
    p("math", ""+Math.sqrt(2)+" "+Math.round(2.5)+" "+Math.max(3,9)+" "+Math.abs(-4)+" "+Math.floor(-1.5)+" "+Math.pow(2,10));
    p("parse", ""+Integer.parseInt("-123")+Integer.toString(255,16)+" "+Integer.toHexString(-1)+" "+Double.valueOf("3.25")); p("u","\u00e5\u4e2d");
    Vector out=new Vector(); new Taker(out).start(); new Giver(out).start();
    p("done", new Date(0).getTime()+"");
  }
}
