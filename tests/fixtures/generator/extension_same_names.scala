import ifj26.*
extension (x:Int)
  def tag:String=s"I$x"
  def empty():String=x.toString
extension (x:String)
  def tag:String=s"S$x"
  def empty():String=x

@main def run(): Unit =
  print(2.tag)
  print("a".tag)
  print(2.empty())
  print("a".empty())
