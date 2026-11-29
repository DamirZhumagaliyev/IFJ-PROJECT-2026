import ifj26.*
def trace(n:Int):Int=
  print(n)
  n
def sum(a:Int)(b:Double)()(c:Int):String=s"$a,$b,$c"

@main def run(): Unit =
  print(sum(trace(1))(trace(2))()(trace(3)))
