import ifj26.*
extension (x:Int)
  def first(y:Int):Int=
    val z=x+y
    z*2
  def second(y:Int):Int=x+y

@main def run(): Unit =
  print(2.first(3))
  print(2.second(4))
