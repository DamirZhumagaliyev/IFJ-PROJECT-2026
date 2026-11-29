import ifj26.*

@main def run(): Unit =
  val a=2147483647
  val b=a+1
  print(s"$b|${b-1}|${a*a}|${-b}|${b / -1}")
