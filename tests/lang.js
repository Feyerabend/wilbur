function put(name, v) { document.write(name + "=" + v + "|"); }
function fact(n) { return n < 2 ? 1 : n * fact(n - 1); }
put("num", 1/3 + " " + 1e21 + " " + 123456789012 + " " + 0.1*3 + " " + 1e-7 + " " + -0 + " " + 5%3 + " " + -7%3 + " " + 7.5%2 + " " + 1/0 + " " + 0/0 + " " + 0x1F);
put("bits", (5&3) + " " + (5|3) + " " + (5^3) + " " + ~5 + " " + (1<<31) + " " + (-1>>>28) + " " + (-9>>1) + " " + (4294967297|0));
put("mix", 1 + "2" + 3 + " " + ("5" * "4") + " " + (1 + 2 + "3") + " " + (true + 1) + " " + ("10" > "9") + " " + (10 > "9") + " " + (null == 0) + " " + ("" == 0));
put("logic", (0 || "a") + " " + (1 && "b") + " " + !0 + " " + (1 ? 2 : 3) + " " + typeof 1 + typeof "" + typeof fact + typeof nothing);
put("fact", fact(20) + " " + fact(25));
var s = "The quick brown fox";
put("str", s.length + s.indexOf("quick") + s.lastIndexOf("o") + s.charAt(4) + s.substring(4, 9) + s.toUpperCase() + s.toLowerCase() + s.indexOf("zz") + s.substring(9, 4));
put("esc", escape("a b&c/\u00e5") + unescape("%41%20b"));
put("parse", parseInt("12px") + " " + parseInt("ff", 16) + " " + parseInt("x") + " " + parseFloat("3.14abc") + " " + parseFloat(".5e1"));
put("math", Math.max(3, 9) + Math.min(3, 9) + " " + Math.round(2.5) + Math.round(-2.5) + Math.floor(-1.5) + Math.ceil(1.2) + " " + Math.sqrt(2) + " " + Math.pow(2, 10) + " " + Math.PI);
var a = new Array(5, 1, 4, 11); a[6] = "z";
put("arr", a.length + " " + a.join("-") + " " + new Array(3, 1, 2).sort() + " " + new Array(1, 2, 3).reverse());
function by(x, y) { return x - y; }
put("sort", new Array(10, 9, 1, 100).sort(by) + " " + new Array(10, 9, 1, 100).sort() + " " + "a,b,c".split(",").length);
function Dog(name) { this.name = name; this.speak = speak; } function speak() { return this.name + "!"; }
var d = new Dog("Rex"); d.age = 3; var keys = ""; for (var k in d) if (k != "speak") keys += k + d[k];
put("obj", d.speak() + d["name"] + keys + (d.none + ""));
var t = ""; for (var i = 0; i < 10; i++) { if (i == 3) continue; if (i == 7) break; t += i; } while (i > 5) i--; t += i;
with (Math) t += floor(PI); put("flow", t);
function outer() { var x = 1; x += arguments.length; return x; } put("args", outer(1, 2, 3) + " " + eval("2+3*4"));
var w = new Date(96, 0, 23, 10, 20, 30); put("date", w.getYear() + " " + w.getMonth() + " " + w.getDate() + " " + w.getDay() + " " + w.getHours() + w.getMinutes() + w.getSeconds() + " " + Date.UTC(97, 0, 14));
