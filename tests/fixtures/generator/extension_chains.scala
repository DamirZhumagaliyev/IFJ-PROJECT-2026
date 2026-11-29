import ifj26.*
extension (x:Int)
  def inc:Int=x+1
  def plus(y:Int):Int=x+y

@main def run(): Unit =
  print(3.inc.inc.plus(4).toString.length)
