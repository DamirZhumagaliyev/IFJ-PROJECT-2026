import ifj26.*
def mark(n:Int,b:Boolean):Boolean=
  print(n)
  b

@main def run(): Unit =
  print((mark(1,true)&&mark(2,false))||mark(3,true))
  print(mark(4,false)&&mark(5,true))
