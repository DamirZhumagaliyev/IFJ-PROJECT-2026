// Syntax demonstration: run with --extensions --ast or --extensions --syntax.
import ifj26.*

case class Point(x: Int, y: Int)
type Result = Int | Point | Unit

extension (value: Int)
  def twice: Int = value * 2
  def plus(other: Int): Int = value + other

def answer: Int = 3
def add(left: Int)(right: Int): Int = left + right
def apply(value: Int, f: (Int) => Int): Int = f(value)

@main def extensionDemo(): Unit =
  val enabled: Boolean = true && !false
  val limit = if enabled then answer.twice else 0
  val scale: (Int) => Int = (value: Int) => value * 2
  val values: List[Int] = (1 to limit by 2).toList ++ List(7, 9)
  val selected = values.filter((value: Int) =>
    val doubled = apply(value, scale)
    doubled > 4
  )
  var sum = 0
  for
    item <- selected
    if item != 7
  do
    sum = add(sum)(item.plus(1))
  val result: Result = Point(sum, selected.head)
  val description = result match
    case point: Int if point > 0 => point.toString
    case Point(x, y) => s"point: ${x + y}"
    case _ => "empty"
  val size = "IFJ26".length
  print(s"$description; size=$size; sum=${sum.twice}; cost=$$0\n")
