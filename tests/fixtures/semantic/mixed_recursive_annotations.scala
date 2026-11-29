import ifj26.*
def a(x:Int):Int=b(x)
def b(x:Int)=a(x)

@main def run():Unit=
  print(a(2))
