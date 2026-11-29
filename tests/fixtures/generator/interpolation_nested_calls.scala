import ifj26.*
def f(n:Int):Int=
  print(n)
  n+1

@main def run(): Unit =
  val x=s"a${f(2)}b${s"c${f(3)}d"}e"
  print(x)
