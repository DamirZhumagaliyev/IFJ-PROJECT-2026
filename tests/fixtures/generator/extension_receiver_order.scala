import ifj26.*
def trace(n:Int):Int=
  print(n)
  n
extension (x:Int)
  def plus(y:Int)(z:Int):Int=x+y+z

@main def run(): Unit =
  print(trace(1).plus(trace(2))(trace(3)))
