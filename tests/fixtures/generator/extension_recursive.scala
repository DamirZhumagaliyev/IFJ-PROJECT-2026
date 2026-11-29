import ifj26.*
extension (x:Int)
  def fact:Int=
    if x<=1 then return 1
    return x*(x-1).fact

@main def run(): Unit =
  print(5.fact)
