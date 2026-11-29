import ifj26.*

@main def run(): Unit =
  print(subStr("abcdef",ord("A",0)-64,strLength("abcd")))
  print(chr(ord("XYZ",1)))
  print(ord("",0))
  print(ord("a",-1))
